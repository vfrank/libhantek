#ifndef HANTEK_VERTICAL_CALIBRATION_H
#define HANTEK_VERTICAL_CALIBRATION_H

#include <stdint.h>
#include <stdbool.h>

#include "hantek_types.h"

#define HANTEK_VDIV_COUNT 12
#define HANTEK_ADC_MODE_COUNT 3

typedef struct {
    double zero_intercept;
    double zero_slope;

    double volts_per_count;

    uint8_t position_min;
    uint8_t position_max;

    bool offset_valid;
    bool gain_valid;

} hantek_vertical_calibration_t;


typedef struct {

    hantek_vertical_calibration_t entries
        [HANTEK_MAX_CHANNELS]
        [HANTEK_VDIV_COUNT]
        [HANTEK_ADC_MODE_COUNT];

} hantek_vertical_calibration_table_t;


void hantek_vertical_calibration_init(
    hantek_vertical_calibration_table_t *table);


int hantek_vertical_calibration_set(
    hantek_vertical_calibration_table_t *table,
    unsigned channel,
    hantek_vdiv_t vdiv,
    uint8_t mode,
    const hantek_vertical_calibration_t *entry);


const hantek_vertical_calibration_t *
hantek_vertical_calibration_get(
    const hantek_vertical_calibration_table_t *table,
    unsigned channel,
    hantek_vdiv_t vdiv,
    uint8_t mode);


#endif
