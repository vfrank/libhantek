
#include <string.h>
#include <stdio.h>
#include <inttypes.h>

#include "scaling.h"
#include "acquisition.h"
#include "hantek_error.h"


static uint64_t monotonic_ms(
    const hantek_protocol_t *proto)
{
    return proto->transport.ops->monotonic_ms(
        proto->transport.ctx);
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

static int prepare_scaling(
    const hantek_config_t *cfg,
    const hantek_vertical_calibration_table_t *calibration,
    hantek_scaling_t scaling[HANTEK_MAX_CHANNELS])
{
    uint8_t mode = hantek_config_channel_mode(cfg);

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {

        scaling[ch] = (hantek_scaling_t){0};

        if (!cfg->channels[ch].enabled)
            continue;

        const hantek_vertical_calibration_t *entry =
            hantek_vertical_calibration_get(
                calibration,
                ch,
                cfg->channels[ch].vdiv,
                mode);

        int rc = hantek_scaling_init_calibrated(
            &scaling[ch],
            &cfg->channels[ch],
            mode,
            entry);

        if (rc != HANTEK_OK)
            return rc;
    }

    return HANTEK_OK;
}

#define TRIGGER_SEARCH_RADIUS 32u

static uint32_t refine_trigger_sample(
    const hantek_frame_t *frame,
    unsigned channel,
    uint8_t level,
    hantek_trigger_slope_t slope)
{
    uint32_t nominal = frame->trigger_sample;

    if (!frame->triggered ||
        frame->sample_count < 2)
        return nominal;

    if (slope != HANTEK_TRIGGER_RISING &&
        slope != HANTEK_TRIGGER_FALLING)
        return nominal;

    uint32_t last = frame->sample_count - 1;

    if (nominal > frame->sample_count)
        return nominal;

    uint32_t begin =
        nominal > TRIGGER_SEARCH_RADIUS
        ? nominal - TRIGGER_SEARCH_RADIUS
        : 1u;

    uint32_t end =
        nominal + TRIGGER_SEARCH_RADIUS;

    if (end > last)
        end = last;

    uint32_t best = nominal;
    uint32_t best_distance = UINT32_MAX;

    for (uint32_t i = begin; i <= end; i++) {

        uint8_t prev;
        uint8_t curr;

        if (hantek_frame_get_sample(
                frame, channel, i - 1, &prev)
            != HANTEK_OK)
            return nominal;

        if (hantek_frame_get_sample(
                frame, channel, i, &curr)
            != HANTEK_OK)
            return nominal;

        bool crossing;

        if (slope == HANTEK_TRIGGER_RISING) {

            crossing =
                prev < level && curr >= level;

        } else {

            crossing =
                prev >= level && curr < level;
        }

        if (!crossing)
            continue;

        uint32_t distance =
            i >= nominal
            ? i - nominal
            : nominal - i;

        if (distance < best_distance) {

            best_distance = distance;
            best = i;
        }
    }

    return best;
}

int hantek_acquisition_capture_ex(
    hantek_protocol_t *proto,
    const hantek_config_t *cfg,
    const hantek_vertical_calibration_table_t *calibration,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_frame_t *frame,
    hantek_acquisition_result_t *result)
{
    if (!result)
        return HANTEK_ERR_INVALID_PARAMETER;

    *result = (hantek_acquisition_result_t){0};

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

    hantek_scaling_t scaling[HANTEK_MAX_CHANNELS];

    ret = prepare_scaling(cfg, calibration, scaling);

    if (ret != HANTEK_OK)
       return ret;

    /* Start acquisition */
    bool readiness_timeout = false;

    ret = hantek_protocol_start(
        proto,
        cfg->trigger.sweep);

    if (ret < 0)
        goto abort_capture;

    /* Wait until acquisition completes */

    uint64_t start_ms = monotonic_ms(proto);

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

        if (monotonic_ms(proto) - start_ms
            >= timeout_ms) {

            ret = HANTEK_ERR_TIMEOUT;
            readiness_timeout = true;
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

    memcpy(frame->scaling, scaling, sizeof(scaling));

    /* Refine hardware trigger position. */

    if (frame->triggered) {

       uint32_t nominal = frame->trigger_sample;

       frame->trigger_sample = refine_trigger_sample(
             frame,
             cfg->trigger.source,
             cfg->trigger.level,
             cfg->trigger.slope);

       int32_t correction =
          (int32_t)frame->trigger_sample -
          (int32_t)nominal;
    }

    return HANTEK_OK;


abort_capture:
    /*
     * Preserve the original acquisition error,
     * but also record the cleanup result.
     */
    result->cleanup_status =
        hantek_protocol_stop(proto);
    /*
     * Only an ordinary acquisition timeout
     * followed by a successful stop is considered
     * safely recoverable.
     */
    result->recovery_required =
        !readiness_timeout ||
        result->cleanup_status != HANTEK_OK;

    return ret;
}

int hantek_acquisition_capture(
    hantek_protocol_t *proto,
    const hantek_config_t *cfg,
    const hantek_vertical_calibration_table_t *calibration,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_frame_t *frame)
{
    hantek_acquisition_result_t result;

    return hantek_acquisition_capture_ex(
        proto,
        cfg,
        calibration,
        buffer,
        capacity,
        timeout_ms,
        frame,
        &result);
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

int hantek_frame_get_voltage(
    const hantek_frame_t *frame,
    unsigned channel,
    uint32_t index,
    double *voltage)
{
    if (voltage == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    uint8_t code;

    int rc = hantek_frame_get_sample(
        frame,
        channel,
        index,
        &code);

    if (rc != HANTEK_OK)
        return rc;

    *voltage = hantek_scaling_adc_to_voltage(
        &frame->scaling[channel],
        code);

    return HANTEK_OK;
}


