#ifndef HANTEK_SCALING_H
#define HANTEK_SCALING_H

#include "hantek_types.h"
#include "vertical_calibration.h"

double hantek_scaling_counts_per_div(
    uint8_t mode
);

double hantek_scaling_zero_code(
    uint8_t position,
    hantek_vdiv_t vdiv,
    uint8_t mode
);

int hantek_scaling_init(
    hantek_scaling_t *scaling,
    const hantek_channel_config_t *config,
    uint8_t mode
);

double hantek_scaling_adc_to_voltage(
    const hantek_scaling_t *scaling,
    uint8_t code
);

int hantek_scaling_voltage_to_adc(
    const hantek_scaling_t *scaling,
    double voltage,
    uint8_t *code);

int hantek_scaling_init_calibrated(
    hantek_scaling_t *scaling,
    const hantek_channel_config_t *config,
    uint8_t mode,
    const hantek_vertical_calibration_t *calibration);

int hantek_scaling_prepare_channel(
    const hantek_config_t *config,
    const hantek_vertical_calibration_table_t *calibration,
    unsigned channel,
    hantek_scaling_t *scaling);

#endif /* HANTEK_SCALING_H */
