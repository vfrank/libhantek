#ifndef HANTEK_H
#define HANTEK_H

#include "hantek_types.h"
#include "hantek_error.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Device constrain constants */
#define HANTEK_TRIGGER_LEVEL_MAX 228

/* Opaque device context */

typedef struct hantek_device hantek_device_t;


/* Object lifecycle */

int hantek_create(
    hantek_device_t **device
);

void hantek_destroy(
    hantek_device_t *device
);

/* Hardware lifecycle */

int hantek_open(
    hantek_device_t *device
);

void hantek_close(
    hantek_device_t *device
);

/* Device information */

int hantek_get_info(
    const hantek_device_t *device,
    hantek_device_info_t *info
);


/* Device configuration */

int hantek_configure(
    hantek_device_t *device,
    const hantek_config_t *config
);


int hantek_get_config(
    const hantek_device_t *device,
    hantek_config_t *config
);

/* Configuration initialization */

int hantek_config_default(
    hantek_config_t *config
);

double hantek_config_sample_interval_ns(
    const hantek_config_t *cfg);

/* Waveform acquisition */

int hantek_capture(
    hantek_device_t *device,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_frame_t *frame);

/* Waveform access */

int hantek_frame_get_sample(
    const hantek_frame_t *frame,
    unsigned channel,
    uint32_t index,
    uint8_t *sample);

int hantek_frame_get_voltage(
    const hantek_frame_t *frame,
    unsigned channel,
    uint32_t index,
    double *voltage);

/* calibrations access */

int hantek_load_offset_calibration(
    hantek_device_t *device,
    const char *filename);

int hantek_zero_calibrate(
    hantek_device_t *device,
    unsigned channel,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms);

int hantek_zero_clear(
    hantek_device_t *device,
    unsigned channel);

int hantek_zero_get(
    const hantek_device_t *device,
    unsigned channel,
    double *correction);

int hantek_zero_calibrate_all(
    hantek_device_t *device,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_zero_report_t *report);

/* All four inputs must be grounded before calibration. */
int hantek_zero_calibrate_full(
    hantek_device_t *device,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_zero_full_report_t *report);

int hantek_zero_save(
    const hantek_device_t *device,
    const char *filename);

int hantek_zero_load(
    hantek_device_t *device,
    const char *filename);

int hantek_zero_get_timestamp(
    const hantek_device_t *device,
    int64_t *timestamp);

/* Read-only query in OPEN or CONFIGURED state, including empty tables.
 * No transport I/O. On error, *status is unchanged.
 * Serialize with other operations on the same device.
 */
int hantek_zero_get_status(
    const hantek_device_t *device,
    hantek_zero_status_t *status);

bool hantek_recovery_required(
    const hantek_device_t *device);

/* Vertical scaling */

int hantek_get_scaling(
    const hantek_device_t *device,
    const hantek_config_t *config,
    unsigned channel,
    hantek_scaling_t *scaling);

double hantek_scaling_adc_to_voltage(
    const hantek_scaling_t *scaling,
    uint8_t code);

int hantek_scaling_voltage_to_adc(
    const hantek_scaling_t *scaling,
    double voltage,
    uint8_t *code);

#ifdef __cplusplus
}
#endif

#endif /* HANTEK_H */
