#ifndef HANTEK_ZERO_MEASUREMENT_H
#define HANTEK_ZERO_MEASUREMENT_H

#include <stdbool.h>
#include <stdint.h>

#include "hantek_types.h"
#include "statistics.h"


typedef struct {
    hantek_statistics_t samples;
    hantek_statistics_t frame_means;

    double static_zero;

    bool saturated;

} hantek_zero_channel_measurement_t;


typedef struct {
    hantek_zero_channel_measurement_t channels
        [HANTEK_MAX_CHANNELS];

    uint8_t channel_mask;

    unsigned frame_count;

} hantek_zero_measurement_t;


void hantek_zero_measurement_init(
    hantek_zero_measurement_t *measurement);


int hantek_zero_measurement_add_frame(
    hantek_zero_measurement_t *measurement,
    const hantek_frame_t *frame);


int hantek_zero_measurement_get_correction(
    const hantek_zero_measurement_t *measurement,
    unsigned channel,
    double *correction);

#endif
