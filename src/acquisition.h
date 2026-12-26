#ifndef HANTEK_ACQUISITION_H
#define HANTEK_ACQUISITION_H

#include "hantek_types.h"
#include "protocol.h"
#include "config.h"
#include "vertical_calibration.h"

#define HANTEK_STALE_FRAMES      16
#define HANTEK_POLL_INTERVAL_MS  20
#define HANTEK_TRIGGER_LEVEL_MAX 228u

int hantek_frame_get_sample(
    const hantek_frame_t *frame,
    unsigned channel,
    uint32_t index,
    uint8_t *sample
);

int hantek_frame_get_voltage(
    const hantek_frame_t *frame,
    unsigned channel,
    uint32_t index,
    double *voltage
);

typedef struct {
    int cleanup_status;
    bool recovery_required;
} hantek_acquisition_result_t;

int hantek_acquisition_capture(
    hantek_protocol_t *proto,
    const hantek_config_t *cfg,
    const hantek_vertical_calibration_table_t *calibration,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_frame_t *frame
);

int hantek_acquisition_capture_ex(
    hantek_protocol_t *proto,
    const hantek_config_t *cfg,
    const hantek_vertical_calibration_table_t *calibration,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_frame_t *frame,
    hantek_acquisition_result_t *result);


#endif /* HANTEK_ACQUISITION_H */
