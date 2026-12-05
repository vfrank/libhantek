
#define _POSIX_C_SOURCE 200809L

#include <time.h>
#include <string.h>

#include "acquisition.h"
#include "hantek_error.h"


static uint64_t monotonic_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);

    return (uint64_t)ts.tv_sec * 1000
         + (uint64_t)ts.tv_nsec / 1000000;
}


static uint8_t frame_stride(unsigned n)
{
    return n >= 3 ? 4 : (uint8_t)n;
}


static int read_ram(
    hantek_protocol_t *proto,
    uint16_t start_address,
    uint8_t *buffer,
    size_t bytes)
{
    int ret = hantek_protocol_set_read_address(
        proto,
        start_address
    );

    if (ret < 0)
        return ret;

    ret = hantek_protocol_readback(
        proto,
        (uint32_t)bytes
    );

    if (ret < 0)
        return ret;

    size_t received = 0;

    while (received < bytes) {

        size_t remaining = bytes - received;

        ret = hantek_protocol_recv(
            proto,
            buffer + received,
            remaining
        );

        if (ret < 0)
            return ret;

        if (ret == 0 ||
            (size_t)ret > remaining)
            return HANTEK_ERR_PROTOCOL;

        received += (size_t)ret;
    }

    return HANTEK_OK;
}

int hantek_acquisition_capture(
    hantek_protocol_t *proto,
    const hantek_config_t *cfg,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_frame_t *frame)
{
    if (!proto || !buffer || !frame ||
        timeout_ms == 0)
        return HANTEK_ERR_INVALID_PARAMETER;

    memset(frame, 0, sizeof(*frame));

    int ret = hantek_config_validate(cfg);

    if (ret < 0)
        return ret;

    unsigned n =
        hantek_config_enabled_count(cfg);

    uint8_t stride = frame_stride(n);

    size_t bytes =
        (size_t)cfg->buffer_len * stride;

    if (capacity < bytes)
        return HANTEK_ERR_BUFFER_TOO_SMALL;

    /* Start acquisition */

    ret = hantek_protocol_start(
        proto,
        cfg->trigger.sweep
    );

    if (ret < 0)
        return ret;

    /* Wait until acquisition completes */

    uint64_t start_ms = monotonic_ms();

    uint16_t state;

    while (1) {

        ret = hantek_protocol_get_state(
            proto,
            &state
        );

        if (ret < 0)
            goto abort_capture;

        if (state & HANTEK_STATE_DATA_READY)
            break;

        if (monotonic_ms() - start_ms
            >= timeout_ms) {

            ret = HANTEK_ERR_TIMEOUT;
            goto abort_capture;
        }

        proto->transport.ops->delay(
            proto->transport.ctx,
            HANTEK_POLL_INTERVAL_MS
        );
    }

    /* Read acquisition buffer status */

    hantek_buffer_status_t status;

    ret = hantek_protocol_get_buffer_status(
        proto,
        &status
    );

    if (ret < 0)
        goto abort_capture;

    bool triggered =
        (state & HANTEK_STATE_TRIGGERED) != 0;

    /* Calculate RAM read address */

    uint16_t start_address = 0;

    if (triggered) {

        start_address = (uint16_t)(
            ((uint32_t)status.end_address
             - (uint32_t)bytes)
            & 0xFFF8u
        );
    }

    /* Receive waveform */

    ret = read_ram(
        proto,
        start_address,
        buffer,
        bytes
    );

    if (ret < 0)
        goto abort_capture;

    /* Discard stale samples if untriggered */

    uint32_t skip = triggered
        ? 0
        : HANTEK_STALE_FRAMES;

    if (skip > cfg->buffer_len)
        skip = cfg->buffer_len;

    /* Fill frame descriptor */

    frame->data = buffer;
    frame->data_len = bytes;

    frame->channel_mask =
        hantek_config_channel_mask(cfg);

    frame->stride = stride;

    frame->sample_count =
        cfg->buffer_len - skip;

    frame->skip_samples = skip;

    frame->sample_interval_ns =
        hantek_config_sample_interval_ns(cfg);

    frame->triggered = triggered;

    frame->trigger_sample = triggered
        ? hantek_protocol_pre_trigger_samples(
            cfg->buffer_len,
            cfg->trigger.horizontal_position_percent
          )
        : 0;

    frame->state = state;

    frame->trigger_address =
        status.trigger_address;

    frame->end_address =
        status.end_address;

    frame->start_address = start_address;

    return HANTEK_OK;


abort_capture:

    /* Best-effort stop, preserve original error. */

    (void)hantek_protocol_stop(proto);

    return ret;
}

int hantek_frame_get_sample(
    const hantek_frame_t *frame,
    unsigned channel,
    uint32_t index,
    uint8_t *sample)
{
    if (!frame || !frame->data || !sample)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (channel >= HANTEK_MAX_CHANNELS)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (!(frame->channel_mask & (1u << channel)))
        return HANTEK_ERR_INVALID_PARAMETER;

    if (index >= frame->sample_count)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (frame->stride != 1 &&
        frame->stride != 2 &&
        frame->stride != 4)
        return HANTEK_ERR_PROTOCOL;

    unsigned offset = 0;

    if (frame->stride == 4) {

        offset = channel;

    } else {

        /* Count enabled channels preceding
           the requested channel. */

        for (unsigned ch = 0;
             ch < channel; ch++) {

            if (frame->channel_mask & (1u << ch))
                offset++;
        }
    }

    if (offset >= frame->stride)
        return HANTEK_ERR_PROTOCOL;

    size_t address =
        ((size_t)index + frame->skip_samples)
        * frame->stride + offset;

    if (address >= frame->data_len)
        return HANTEK_ERR_PROTOCOL;

    *sample = frame->data[address];

    return HANTEK_OK;
}

