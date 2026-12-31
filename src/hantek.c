#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>

#include "hantek.h"

#include "transport_usb.h"
#include "protocol.h"
#include "calibration.h"
#include "hardware.h"
#include "config.h"
#include "acquisition.h"
#include "scaling.h"
#include "vertical_calibration.h"
#include "calibration_csv.h"
#include "zero_correction.h"
#include "zero_measurement.h"
#include "zero_csv.h"
#include "calibration_fingerprint.h"
#include "hantek_internal.h"

#define HANTEK_ZERO_CAPTURE_REPEATS 5

static int capture_raw(
    hantek_device_t *device,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_frame_t *frame);

struct hantek_device {

    hantek_device_state_t state;

    /* Communication */

    bool owns_usb;

    transport_usb_t usb;
    hantek_protocol_t protocol;

    /* Device information */

    hantek_device_info_t info;
    uint16_t fpga_version;

    /* Calibration */

    hantek_calibration_t calibration;
    hantek_amp_calibration_t amp_calibration;
    hantek_vertical_calibration_table_t vertical_calibration;
    hantek_zero_correction_t zero_correction;
    int64_t zero_timestamp;

    /* Current configuration */

    hantek_config_t config;

    /* Transport scratch buffer */

    uint8_t usb_buffer[HANTEK_USB_PACKET_SIZE];
};

static int64_t current_timestamp(void)
{
    time_t now = time(NULL);

    if (now == (time_t)-1 || now <= 0)
        return 0;

    return (int64_t)now;
}


static void reset_runtime_calibration(
    hantek_device_t *device)
{
    hantek_zero_correction_init(
        &device->zero_correction);

    device->zero_timestamp = 0;
}


static void update_zero_timestamp(
    hantek_device_t *device,
    int64_t timestamp)
{
    if (device->zero_timestamp == 0 ||
        timestamp < device->zero_timestamp) {

        device->zero_timestamp = timestamp;
    }
}

#define HANTEK_QUICK_ZERO_TIMEBASE 15
#define HANTEK_QUICK_ZERO_MODE      4
#define HANTEK_QUICK_ZERO_REPEATS   5
#define HANTEK_QUICK_ZERO_SETTLING  1

static int measure_zero_range_ex(
    hantek_device_t *device,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    unsigned settling,
    unsigned repeats,
    hantek_zero_measurement_t *measurement)
{
    hantek_frame_t frame;

    hantek_zero_measurement_init(measurement);

    /*
     * Discard settling frames.
     */

    for (unsigned i = 0;
          i < settling; i++) {

       int rc = capture_raw(
             device,
             buffer,
             capacity,
             timeout_ms,
             &frame);

        if (rc != HANTEK_OK)
            return rc;
    }

    /*
     * Collect measurement frames.
     */

    for (unsigned i = 0;
         i < repeats; i++) {

       int rc = capture_raw(
             device,
             buffer,
             capacity,
             timeout_ms,
             &frame);

        if (rc != HANTEK_OK)
            return rc;

        rc = hantek_zero_measurement_add_frame(
            measurement,
            &frame);

        if (rc != HANTEK_OK)
            return rc;
    }

    return HANTEK_OK;
}

static int measure_zero_range(
    hantek_device_t *device,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_zero_measurement_t *measurement)
{
    return measure_zero_range_ex(
        device, buffer, capacity, timeout_ms,
        HANTEK_QUICK_ZERO_SETTLING,
        HANTEK_QUICK_ZERO_REPEATS,
        measurement);
}

static void make_zero_result(
    const hantek_zero_measurement_t *measurement,
    unsigned channel,
    hantek_zero_result_t *result)
{
    const hantek_zero_channel_measurement_t *ch =
        &measurement->channels[channel];

    *result = (hantek_zero_result_t){0};

    result->sample_count = ch->samples.count;

    result->frame_count = measurement->frame_count;

    result->mean = ch->samples.mean;

    result->stddev =
        hantek_statistics_stddev(&ch->samples);

    result->min = ch->samples.min;
    result->max = ch->samples.max;

    result->frame_mean_stddev =
        hantek_statistics_stddev(&ch->frame_means);

    result->static_zero = ch->static_zero;

    result->saturated = ch->saturated;

    int rc = hantek_zero_measurement_get_correction(
        measurement,
        channel,
        &result->correction);

    result->valid = (rc == HANTEK_OK);
}

static int capture_raw(
    hantek_device_t *device,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_frame_t *frame)
{
    if (device->state != HANTEK_DEVICE_CONFIGURED)
        return HANTEK_ERR_INVALID_STATE;

    hantek_acquisition_result_t result;

    int rc = hantek_acquisition_capture_ex(
        &device->protocol,
        &device->config,
        &device->vertical_calibration,
        buffer,
        capacity,
        timeout_ms,
        frame,
        &result);

    if (result.recovery_required)
        device->state = HANTEK_DEVICE_ERROR;

    return rc;
}

static int device_initialize(
    hantek_device_t *device,
    transport_t transport)
{
    int rc;

    /* Initialize protocol. */

    rc = hantek_protocol_init(
        &device->protocol,
        transport);

    if (rc != HANTEK_OK)
        return rc;

    /* Reset device and obtain FPGA version. */

    rc = hantek_protocol_reset(
        &device->protocol,
        &device->fpga_version);

    if (rc != HANTEK_OK)
        return rc;

    /* Read device information. */

    rc = hantek_protocol_read_info(
        &device->protocol,
        &device->info);

    if (rc != HANTEK_OK)
        return rc;

    /* Read factory calibration. */

    rc = hantek_calibration_read(
        &device->protocol,
        &device->calibration);

    if (rc != HANTEK_OK)
        return rc;

    /* Read amplitude calibration. */

    rc = hantek_amp_calibration_read(
        &device->protocol,
        &device->amp_calibration);

    if (rc == HANTEK_ERR_BAD_CALIBRATION) {

        hantek_amp_calibration_default(
            &device->amp_calibration);

    } else if (rc != HANTEK_OK) {

        return rc;
    }

    /* Initialize ADC and PLL. */

    rc = hantek_hardware_init(
        &device->protocol);

    if (rc != HANTEK_OK)
        return rc;

    device->state = HANTEK_DEVICE_OPEN;

    return HANTEK_OK;
}

int hantek_create(hantek_device_t **device)
{
    if (device == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    *device = NULL;

    hantek_device_t *ctx = calloc(1, sizeof(*ctx));

    if (ctx == NULL)
        return HANTEK_ERR_NO_MEMORY;

    ctx->state = HANTEK_DEVICE_CLOSED;

    hantek_vertical_calibration_init(
          &ctx->vertical_calibration);

    reset_runtime_calibration(ctx);

    *device = ctx;

    return HANTEK_OK;
}


void hantek_destroy(hantek_device_t *device)
{
    if (device == NULL)
        return;

    hantek_close(device);

    free(device);
}

int hantek_open(hantek_device_t *device)
{
    if (device == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_CLOSED)
        return HANTEK_ERR_INVALID_STATE;

    int rc = transport_usb_open(
        &device->usb,
        device->usb_buffer,
        sizeof(device->usb_buffer));

    if (rc != HANTEK_OK)
        return rc;

    device->owns_usb = true;

    rc = device_initialize(
        device,
        transport_usb_get_transport(&device->usb));

    if (rc != HANTEK_OK) {

        transport_usb_close(&device->usb);

        device->owns_usb = false;

        memset(&device->protocol,
               0,
               sizeof(device->protocol));

        device->state = HANTEK_DEVICE_CLOSED;
    }

    return rc;
}

int hantek_open_with_transport(
    hantek_device_t *device,
    transport_t transport)
{
    if (device == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_CLOSED)
        return HANTEK_ERR_INVALID_STATE;

    device->owns_usb = false;

    int rc = device_initialize(
        device,
        transport);

    if (rc != HANTEK_OK) {

        memset(&device->protocol,
               0,
               sizeof(device->protocol));

        device->state = HANTEK_DEVICE_CLOSED;
    }

    return rc;
}

void hantek_close(hantek_device_t *device)
{
    if (device == NULL)
        return;

    reset_runtime_calibration(device);

    hantek_vertical_calibration_init(
        &device->vertical_calibration);

    if (device->state == HANTEK_DEVICE_CLOSED)
        return;

    /* Best-effort acquisition stop. */

    if (device->state == HANTEK_DEVICE_CONFIGURED ||
        device->state == HANTEK_DEVICE_ERROR) {

        (void)hantek_protocol_stop(
            &device->protocol);
    }

    /* Release owned transport resources. */

    if (device->owns_usb) {

        transport_usb_close(&device->usb);
    }

    device->owns_usb = false;

    memset(&device->protocol,
           0,
           sizeof(device->protocol));

    device->state = HANTEK_DEVICE_CLOSED;
}

int hantek_get_state(
    const hantek_device_t *device,
    hantek_device_state_t *state)
{
    if (device == NULL || state == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    *state = device->state;

    return HANTEK_OK;
}

int hantek_get_info(
    const hantek_device_t *device,
    hantek_device_info_t *info)
{
    if (device == NULL || info == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state == HANTEK_DEVICE_CLOSED)
        return HANTEK_ERR_INVALID_STATE;

    *info = device->info;

    return HANTEK_OK;
}

int hantek_configure(
    hantek_device_t *device,
    const hantek_config_t *config)
{
    if (device == NULL || config == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_OPEN &&
        device->state != HANTEK_DEVICE_CONFIGURED)
        return HANTEK_ERR_INVALID_STATE;

    /* Validate before modifying hardware. */

    int rc = hantek_config_validate(config);

    if (rc != HANTEK_OK)
        return rc;

    /*
     * Hardware configuration is no longer
     * guaranteed once register writes begin.
     */

    device->state = HANTEK_DEVICE_ERROR;

    rc = hantek_hardware_configure(
        &device->protocol,
        config,
        &device->calibration,
        &device->amp_calibration,
        device->info.pcb_revision,
        device->fpga_version);

    if (rc != HANTEK_OK)
        return rc;

    /* Commit the configuration. */

    device->config = *config;

    device->state = HANTEK_DEVICE_CONFIGURED;

    return HANTEK_OK;
}

int hantek_get_config(
    const hantek_device_t *device,
    hantek_config_t *config)
{
    if (device == NULL || config == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_CONFIGURED)
        return HANTEK_ERR_INVALID_STATE;

    *config = device->config;

    return HANTEK_OK;
}

int hantek_load_offset_calibration(
    hantek_device_t *device,
    const char *filename)
{
    if (device == NULL ||
        filename == NULL ||
        filename[0] == '\0')
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_OPEN &&
        device->state != HANTEK_DEVICE_CONFIGURED)
        return HANTEK_ERR_INVALID_STATE;

    int rc = hantek_calibration_csv_load_offset(
          filename,
          &device->vertical_calibration);

    if (rc == HANTEK_OK)
       reset_runtime_calibration(device);

    return rc;
}

static int apply_runtime_correction(
    const hantek_device_t *device,
    const hantek_config_t *config,
    unsigned channel,
    hantek_scaling_t *scaling)
{
    const hantek_channel_config_t *ch_cfg =
        &config->channels[channel];

    if (!ch_cfg->enabled ||
        ch_cfg->position != 128 ||
        ch_cfg->coupling != HANTEK_COUPLING_DC)
        return HANTEK_OK;

    uint8_t mode =
        hantek_config_channel_mode(config);

    return hantek_zero_correction_apply(
        &device->zero_correction,
        channel,
        ch_cfg->vdiv,
        mode,
        ch_cfg->bandwidth_limit,
        scaling);
}

int hantek_get_scaling(
    const hantek_device_t *device,
    const hantek_config_t *config,
    unsigned channel,
    hantek_scaling_t *scaling)
{
    if (!device ||
        !config ||
        !scaling ||
        channel >= HANTEK_MAX_CHANNELS)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_OPEN &&
        device->state != HANTEK_DEVICE_CONFIGURED)
        return HANTEK_ERR_INVALID_STATE;

    hantek_scaling_t result;

    int rc = hantek_scaling_prepare_channel(
        config,
        &device->vertical_calibration,
        channel,
        &result);

    if (rc != HANTEK_OK)
        return rc;

    rc = apply_runtime_correction(
        device,
        config,
        channel,
        &result);

    if (rc != HANTEK_OK)
        return rc;

    *scaling = result;

    return HANTEK_OK;
}

int hantek_capture(
    hantek_device_t *device,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_frame_t *frame)
{
    if (frame != NULL)
        memset(frame, 0, sizeof(*frame));

    if (device == NULL ||
        buffer == NULL ||
        frame == NULL ||
        timeout_ms == 0)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_CONFIGURED)
        return HANTEK_ERR_INVALID_STATE;

    int rc = capture_raw(
        device,
        buffer,
        capacity,
        timeout_ms,
        frame);

    if (rc != HANTEK_OK)
        return rc;

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS;
         ch++) {

        rc = apply_runtime_correction(
            device,
            &device->config,
            ch,
            &frame->scaling[ch]);

        if (rc != HANTEK_OK) {

            memset(frame, 0, sizeof(*frame));

            return rc;
        }
    }

    return HANTEK_OK;
}

int hantek_zero_clear(
    hantek_device_t *device,
    unsigned channel)
{
    if (device == NULL ||
        channel >= HANTEK_MAX_CHANNELS)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_CONFIGURED)
        return HANTEK_ERR_INVALID_STATE;

    uint8_t mode =
       hantek_config_channel_mode(&device->config);

    int rc = hantek_zero_correction_clear(
          &device->zero_correction,
          channel,
          device->config.channels[channel].vdiv,
          mode,
          device->config.channels[channel].bandwidth_limit);

    if (rc == HANTEK_OK &&
          hantek_zero_correction_count(
             &device->zero_correction) == 0) {

       device->zero_timestamp = 0;
    }

    return rc;
}

int hantek_zero_get(
    const hantek_device_t *device,
    unsigned channel,
    double *correction)
{
    if (device == NULL ||
        correction == NULL ||
        channel >= HANTEK_MAX_CHANNELS)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_CONFIGURED)
        return HANTEK_ERR_INVALID_STATE;

    const hantek_channel_config_t *ch_cfg =
        &device->config.channels[channel];

    if (!ch_cfg->enabled ||
        ch_cfg->position != 128 ||
        ch_cfg->coupling != HANTEK_COUPLING_DC)
        return HANTEK_ERR_INVALID_STATE;

    uint8_t mode =
        hantek_config_channel_mode(&device->config);

    return hantek_zero_correction_get(
        &device->zero_correction,
        channel,
        ch_cfg->vdiv,
        mode,
        ch_cfg->bandwidth_limit,
        correction);
}

int hantek_zero_calibrate(
    hantek_device_t *device,
    unsigned channel,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms)
{
    if (device == NULL ||
        buffer == NULL ||
        channel >= HANTEK_MAX_CHANNELS ||
        timeout_ms == 0)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_CONFIGURED)
        return HANTEK_ERR_INVALID_STATE;

    const hantek_channel_config_t *ch_cfg =
        &device->config.channels[channel];

    if (!ch_cfg->enabled)
        return HANTEK_ERR_INVALID_STATE;

    if (ch_cfg->coupling != HANTEK_COUPLING_DC)
        return HANTEK_ERR_INVALID_STATE;

    if (ch_cfg->position != 128 ||
          ch_cfg->bandwidth_limit)
       return HANTEK_ERR_INVALID_STATE;

    if (device->config.trigger.sweep != HANTEK_TRIGGER_AUTO)
        return HANTEK_ERR_INVALID_STATE;

    int64_t timestamp = current_timestamp();

    if (timestamp == 0)
       return HANTEK_ERR_FILE_IO;

    uint64_t sum = 0;
    uint64_t count = 0;

    double static_zero = 0.0;

    hantek_frame_t frame;

    for (unsigned repeat = 0;
         repeat < HANTEK_ZERO_CAPTURE_REPEATS;
         repeat++) {

        /*
         * Capture directly through the acquisition layer.
         * Do not apply the previous runtime correction.
         */

       int rc = capture_raw(
             device,
             buffer,
             capacity,
             timeout_ms,
             &frame);

        if (rc != HANTEK_OK)
            return rc;

        static_zero = frame.scaling[channel].zero_code;

        for (uint32_t i = 0;
             i < frame.sample_count;
             i++) {

            uint8_t sample;

            rc = hantek_frame_get_sample(
                &frame,
                channel,
                i,
                &sample);

            if (rc != HANTEK_OK)
                return rc;

            /* Reject saturated samples. */

            if (sample == 0 || sample == 255)
                return HANTEK_ERR_BAD_CALIBRATION;

            sum += sample;
            count++;
        }
    }

    if (count == 0)
        return HANTEK_ERR_BAD_CALIBRATION;

    double mean = (double)sum / (double)count;

    double correction = mean - static_zero;

    /*
     * Commit only after successful measurement.
     */

    uint8_t mode =
       hantek_config_channel_mode(&device->config);

    int rc = hantek_zero_correction_set(
          &device->zero_correction,
          channel,
          device->config.channels[channel].vdiv,
          mode,
          false,
          correction);

    if (rc == HANTEK_OK)
       update_zero_timestamp(device, timestamp);

    return rc;
}

int hantek_zero_calibrate_all(
    hantek_device_t *device,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_zero_report_t *report)
{
    if (report != NULL)
        *report = (hantek_zero_report_t){0};

    if (device == NULL ||
        buffer == NULL ||
        report == NULL ||
        timeout_ms == 0)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_CONFIGURED)
        return HANTEK_ERR_INVALID_STATE;

    if (capacity < HANTEK_MAX_FRAME_BYTES) {
       report->calibration_status =
          HANTEK_ERR_BUFFER_TOO_SMALL;
       return HANTEK_ERR_BUFFER_TOO_SMALL;
    }

    int64_t timestamp = current_timestamp();

    if (timestamp == 0) {
       report->calibration_status =
          HANTEK_ERR_FILE_IO;
       return HANTEK_ERR_FILE_IO;
    }

    /*
     * Determine whether the table contains
     * corrections that quick-zero will not replace.
     *
     * Quick-zero replaces only ADC mode 4,
     * bandwidth limit OFF entries.
     */

    unsigned replaced_count = 0;

    for (unsigned ch = 0;
          ch < HANTEK_MAX_CHANNELS; ch++) {

       for (unsigned v = 0;
             v < HANTEK_VDIV_COUNT; v++) {

          double correction;

          if (hantek_zero_correction_get(
                   &device->zero_correction,
                   ch,
                   (hantek_vdiv_t)v,
                   HANTEK_QUICK_ZERO_MODE,
                   false,
                   &correction) == HANTEK_OK) {

             replaced_count++;
          }
       }
    }

    bool preserve_timestamp =
       hantek_zero_correction_count(
             &device->zero_correction) > replaced_count;

    /*
     * Save the original configuration.
     */

    hantek_config_t saved_config = device->config;

    /*
     * Preserve existing corrections, including
     * corrections for ADC modes 1 and 2.
     */

    hantek_zero_correction_t pending =
        device->zero_correction;

    /*
     * Prepare calibration configuration.
     */

    hantek_config_t cfg = saved_config;

    cfg.timebase = HANTEK_QUICK_ZERO_TIMEBASE;

    cfg.buffer_len = HANTEK_BUFFER_LEN;

    cfg.trigger.source = 0;
    cfg.trigger.level = 128;
    cfg.trigger.sweep = HANTEK_TRIGGER_AUTO;
    cfg.trigger.slope = HANTEK_TRIGGER_RISING;
    cfg.trigger.horizontal_position_percent = 50.0;

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        cfg.channels[ch].enabled = true;

        cfg.channels[ch].position = 128;

        cfg.channels[ch].coupling =
            HANTEK_COUPLING_DC;

        cfg.channels[ch].bandwidth_limit = false;
    }

    report->mode = HANTEK_QUICK_ZERO_MODE;

    int rc = HANTEK_OK;

    /*
     * Sweep all voltage ranges.
     */

    for (unsigned v = 0;
         v < HANTEK_VDIV_COUNT; v++) {

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS; ch++) {

            cfg.channels[ch].vdiv =
                (hantek_vdiv_t)v;
        }

        rc = hantek_configure(device, &cfg);

        if (rc != HANTEK_OK)
            break;

        hantek_zero_measurement_t measurement;

        rc = measure_zero_range(
            device,
            buffer,
            capacity,
            timeout_ms,
            &measurement);

        /*
         * Preserve available diagnostic information.
         */

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS; ch++) {

            make_zero_result(
                &measurement,
                ch,
                &report->results[ch][v]);
        }

        if (rc != HANTEK_OK)
            break;

        /*
         * Validate and store corrections.
         */

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS; ch++) {

            const hantek_zero_result_t *result =
                &report->results[ch][v];

            if (!result->valid) {

                rc = HANTEK_ERR_BAD_CALIBRATION;

                break;
            }

            rc = hantek_zero_correction_set(
                  &pending,
                  ch,
                  (hantek_vdiv_t)v,
                  HANTEK_QUICK_ZERO_MODE,
                  false,
                  result->correction);

            if (rc != HANTEK_OK)
                break;
        }

        if (rc != HANTEK_OK)
            break;

        report->completed_ranges++;
    }

    report->calibration_status = rc;

    /*
     * Restore the original configuration only
     * if the hardware state is still reliable.
     */

    int restore_rc;

    if (device->state == HANTEK_DEVICE_ERROR) {

       restore_rc = HANTEK_ERR_INVALID_STATE;

    } else {

       restore_rc = hantek_configure(
             device,
             &saved_config);
    }

    report->restore_status = restore_rc;

    if (rc != HANTEK_OK)
       return rc;

    if (restore_rc != HANTEK_OK)
       return restore_rc;

    /*
     * Commit only after successful calibration
     * and successful configuration restoration.
     */

    device->zero_correction = pending;

    if (preserve_timestamp)
       update_zero_timestamp(device, timestamp);
    else
       device->zero_timestamp = timestamp;

    report->committed = true;

    return HANTEK_OK;
}

/*
 * Full zero calibration. ADC mode 2 at 2mV/div is measured
 * with every channel mask; each applicable mask has equal
 * weight in the final channel correction.
 */

#define FULL_ZERO_MODE1_TIMEBASE      3u
#define FULL_ZERO_MODE2_TIMEBASE      7u
#define FULL_ZERO_MODE4_TIMEBASE      HANTEK_QUICK_ZERO_TIMEBASE
#define FULL_ZERO_SENSITIVE_SETTLING 5u
#define FULL_ZERO_SENSITIVE_REPEATS  20u

static const uint8_t full_zero_modes[] = {1, 2, 4};

static const uint8_t full_zero_masks1[] = {
    0x01, 0x02, 0x04, 0x08
};

static const uint8_t full_zero_masks2[] = {
    0x03, 0x0C
};

static const uint8_t full_zero_masks2_sensitive[] = {
    0x01, 0x02, 0x04, 0x08,
    0x03, 0x05, 0x06, 0x09, 0x0A, 0x0C
};

static const uint8_t full_zero_masks4[] = {0x0F};


static unsigned full_zero_expected_measurements(
    hantek_vdiv_t vdiv,
    uint8_t mode)
{
    return vdiv == HANTEK_VDIV_2MV && mode == 2
        ? 4u : 1u;
}


static int full_zero_measure_case(
    hantek_device_t *device,
    hantek_config_t *cfg,
    hantek_vdiv_t vdiv,
    unsigned mode_index,
    unsigned bw,
    uint8_t mask,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_zero_full_report_t *report)
{
    bool source_selected = false;

    uint8_t mode = full_zero_modes[mode_index];

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {

        hantek_channel_config_t *c = &cfg->channels[ch];

        c->enabled = (mask & (1u << ch)) != 0;
        c->vdiv = vdiv;
        c->position = 128;
        c->coupling = HANTEK_COUPLING_DC;
        c->bandwidth_limit = bw != 0;

        if (c->enabled && !source_selected) {

            cfg->trigger.source = (uint8_t)ch;
            source_selected = true;
        }
    }

    if (hantek_config_channel_mode(cfg) != mode ||
        hantek_config_channel_mask(cfg) != mask)
        return HANTEK_ERR_INVALID_PARAMETER;

    int rc = hantek_configure(device, cfg);

    if (rc != HANTEK_OK)
        return rc;

    bool sensitive =
        vdiv == HANTEK_VDIV_2MV && mode == 2;

    unsigned settling = sensitive
        ? FULL_ZERO_SENSITIVE_SETTLING
        : HANTEK_QUICK_ZERO_SETTLING;

    unsigned repeats = sensitive
        ? FULL_ZERO_SENSITIVE_REPEATS
        : HANTEK_QUICK_ZERO_REPEATS;

    hantek_zero_measurement_t measurement;

    rc = measure_zero_range_ex(
        device, buffer, capacity, timeout_ms,
        settling, repeats, &measurement);

    if (rc != HANTEK_OK)
        return rc;

    if (measurement.channel_mask != mask ||
        measurement.frame_count != repeats)
        return HANTEK_ERR_PROTOCOL;

    unsigned expected =
        full_zero_expected_measurements(vdiv, mode);

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {

        if (!(mask & (1u << ch)))
            continue;

        hantek_zero_full_result_t *r =
            &report->results[ch][vdiv][mode_index][bw];

        const hantek_zero_channel_measurement_t *m =
            &measurement.channels[ch];

        r->sample_count += m->samples.count;
        report->processed_samples += m->samples.count;

        if (m->saturated && !r->saturated) {

            r->saturated = true;
            report->saturated_coefficients++;
        }

        double correction;

        rc = hantek_zero_measurement_get_correction(
            &measurement, ch, &correction);

        if (rc != HANTEK_OK)
            return rc;

        if (!isfinite(correction) || fabs(correction) > 255.0 ||
            r->measurements >= expected)
            return HANTEK_ERR_BAD_CALIBRATION;

        if (r->measurements == 0) {

            r->min_correction = correction;
            r->max_correction = correction;

        } else {

            if (correction < r->min_correction)
                r->min_correction = correction;

            if (correction > r->max_correction)
                r->max_correction = correction;
        }

        /*
         * Equal weight per channel mask, not per raw sample.
         * Average incrementally to avoid a second table.
         */
        r->measurements++;

        r->correction +=
            (correction - r->correction) / r->measurements;

        if (r->measurements == expected) {

            r->valid = true;
            report->valid_coefficients++;
        }
    }

    report->completed_configurations++;

    return HANTEK_OK;
}


int hantek_zero_calibrate_full(
    hantek_device_t *device,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_zero_full_report_t *report)
{
    if (!report)
        return HANTEK_ERR_INVALID_PARAMETER;

    *report = (hantek_zero_full_report_t){0};

    if (!device || !buffer || timeout_ms == 0) {

        report->calibration_status = HANTEK_ERR_INVALID_PARAMETER;
        return report->calibration_status;
    }

    if (device->state != HANTEK_DEVICE_CONFIGURED) {

        report->calibration_status = HANTEK_ERR_INVALID_STATE;
        return report->calibration_status;
    }

    if (capacity < HANTEK_MAX_FRAME_BYTES) {

        report->calibration_status = HANTEK_ERR_BUFFER_TOO_SMALL;
        return report->calibration_status;
    }

    int64_t timestamp = current_timestamp();

    if (timestamp == 0) {

        report->calibration_status = HANTEK_ERR_FILE_IO;
        return report->calibration_status;
    }

    const hantek_config_t saved_config = device->config;

    hantek_config_t cfg = saved_config;

    cfg.buffer_len = HANTEK_BUFFER_LEN;
    cfg.trigger.level = 128;
    cfg.trigger.sweep = HANTEK_TRIGGER_AUTO;
    cfg.trigger.slope = HANTEK_TRIGGER_RISING;
    cfg.trigger.horizontal_position_percent = 50.0;

    hantek_zero_correction_t pending;
    hantek_zero_correction_init(&pending);

    int rc = HANTEK_OK;

    for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++) {

        for (unsigned bw = 0; bw < HANTEK_BW_MODE_COUNT; bw++) {

            for (unsigned m = 0; m < HANTEK_ADC_MODE_COUNT; m++) {

                const uint8_t *masks;
                size_t count;

                switch (full_zero_modes[m]) {

                    case 1:
                        cfg.timebase = FULL_ZERO_MODE1_TIMEBASE;
                        masks = full_zero_masks1;
                        count = sizeof(full_zero_masks1);
                        break;

                    case 2:
                        cfg.timebase = FULL_ZERO_MODE2_TIMEBASE;

                        if (v == HANTEK_VDIV_2MV) {

                            masks = full_zero_masks2_sensitive;
                            count = sizeof(full_zero_masks2_sensitive);

                        } else {

                            masks = full_zero_masks2;
                            count = sizeof(full_zero_masks2);
                        }
                        break;

                    default:
                        cfg.timebase = FULL_ZERO_MODE4_TIMEBASE;
                        masks = full_zero_masks4;
                        count = sizeof(full_zero_masks4);
                        break;
                }

                for (size_t i = 0; i < count; i++) {

                    rc = full_zero_measure_case(
                        device, &cfg, (hantek_vdiv_t)v,
                        m, bw, masks[i], buffer, capacity,
                        timeout_ms, report);

                    if (rc != HANTEK_OK)
                        goto restore;
                }
            }
        }
    }

    /*
     * Build the new table only from completed measurements.
     */
    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {
        for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++) {
            for (unsigned m = 0; m < HANTEK_ADC_MODE_COUNT; m++) {
                for (unsigned bw = 0; bw < HANTEK_BW_MODE_COUNT; bw++) {

                    const hantek_zero_full_result_t *r =
                        &report->results[ch][v][m][bw];

                    if (!r->valid || r->saturated ||
                        r->measurements !=
                            full_zero_expected_measurements(
                                (hantek_vdiv_t)v, full_zero_modes[m])) {

                        rc = HANTEK_ERR_BAD_CALIBRATION;
                        goto restore;
                    }

                    rc = hantek_zero_correction_set(
                        &pending, ch, (hantek_vdiv_t)v,
                        full_zero_modes[m], bw != 0, r->correction);

                    if (rc != HANTEK_OK)
                        goto restore;
                }
            }
        }
    }

    if (hantek_zero_correction_count(&pending) !=
        HANTEK_MAX_CHANNELS * HANTEK_VDIV_COUNT *
        HANTEK_ADC_MODE_COUNT * HANTEK_BW_MODE_COUNT)
        rc = HANTEK_ERR_INCOMPLETE_CALIBRATION;

restore:

    report->calibration_status = rc;

    /*
     * Follow the existing recovery policy. Do not attempt
     * more register writes when the hardware is unreliable.
     */
    if (device->state == HANTEK_DEVICE_ERROR) {

        report->restore_status = HANTEK_ERR_INVALID_STATE;

    } else {

        report->restore_attempted = true;
        report->restore_status =
            hantek_configure(device, &saved_config);
    }

    if (rc != HANTEK_OK)
        return rc;

    if (report->restore_status != HANTEK_OK)
        return report->restore_status;

    /*
     * Full calibration replaces every coefficient, so
     * the old timestamp need not be preserved.
     */
    device->zero_correction = pending;
    device->zero_timestamp = timestamp;
    report->committed = true;

    return HANTEK_OK;
}


int hantek_zero_save(
    const hantek_device_t *device,
    const char *filename)
{
    if (!device ||
        !filename ||
        !*filename)

        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_OPEN &&
        device->state != HANTEK_DEVICE_CONFIGURED)

        return HANTEK_ERR_INVALID_STATE;

    if (device->zero_timestamp <= 0 ||
        hantek_zero_correction_count(
            &device->zero_correction) == 0)

        return HANTEK_ERR_INCOMPLETE_CALIBRATION;

    uint64_t fingerprint;

    int rc = hantek_calibration_fingerprint(
          &device->vertical_calibration,
          &fingerprint);

    if (rc != HANTEK_OK)
       return rc;

    return hantek_zero_csv_save(
          filename,
          device->info.serial,
          device->zero_timestamp,
          fingerprint,
          &device->zero_correction);
}


int hantek_zero_load(
    hantek_device_t *device,
    const char *filename)
{
    if (!device ||
        !filename ||
        !*filename)

        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_OPEN &&
        device->state != HANTEK_DEVICE_CONFIGURED)

        return HANTEK_ERR_INVALID_STATE;

    uint64_t fingerprint;

    int rc = hantek_calibration_fingerprint(
          &device->vertical_calibration,
          &fingerprint);

    if (rc != HANTEK_OK)
       return rc;

    return hantek_zero_csv_load(
          filename,
          device->info.serial,
          fingerprint,
          &device->zero_timestamp,
          &device->zero_correction);
}


int hantek_zero_get_timestamp(
    const hantek_device_t *device,
    int64_t *timestamp)
{
    if (!device || !timestamp)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_OPEN &&
        device->state != HANTEK_DEVICE_CONFIGURED)

        return HANTEK_ERR_INVALID_STATE;

    if (device->zero_timestamp <= 0)
        return HANTEK_ERR_INVALID_STATE;

    *timestamp = device->zero_timestamp;

    return HANTEK_OK;
}

int hantek_zero_get_status(
    const hantek_device_t *device,
    hantek_zero_status_t *status)
{
    if (!device || !status)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_OPEN &&
        device->state != HANTEK_DEVICE_CONFIGURED)
        return HANTEK_ERR_INVALID_STATE;

    hantek_zero_status_t result = {0};

    result.total_coefficients =
        HANTEK_MAX_CHANNELS * HANTEK_VDIV_COUNT *
        HANTEK_ADC_MODE_COUNT * HANTEK_BW_MODE_COUNT;

    for (unsigned m = 0; m < HANTEK_ADC_MODE_COUNT; m++)
        for (unsigned bw = 0; bw < HANTEK_BW_MODE_COUNT; bw++)
            for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++)
                for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++) {

                    double correction;
                    int rc = hantek_zero_correction_get(
                        &device->zero_correction,
                        ch, (hantek_vdiv_t)v,
                        full_zero_modes[m], bw != 0, &correction);

                    if (rc == HANTEK_ERR_INVALID_STATE)
                        continue;

                    if (rc != HANTEK_OK)
                        return rc;

                    result.valid_coefficients++;
                    result.valid_by_mode_bw[m][bw]++;
                }

    if (result.valid_coefficients != 0 &&
        device->zero_timestamp > 0)
        result.timestamp = device->zero_timestamp;

    *status = result;

    return HANTEK_OK;
}


bool hantek_recovery_required(
    const hantek_device_t *device)
{
    return device == NULL ||
           device->state == HANTEK_DEVICE_ERROR;
}

