#include <math.h>

#include "config.h"
#include "scaling.h"
#include "hantek_error.h"


typedef struct {
    double lo;
    double hi;
} zero_range_t;


/*
 * Reference coefficients measured on a Hantek 6254BC.
 *
 * These are approximate values and have not yet
 * been calibrated for the 6254BE.
 *
 * Table rows correspond to ADC modes 1, 2 and 4.
 */

static const double counts_per_div[] = {
    21.1,
    21.6,
    24.15
};


/*
 * Columns:
 *   0 - normal vertical range
 *   1 - narrow vertical range
 */

static const zero_range_t zero_ranges[3][2] = {
    { {43.0, 212.0}, {99.0, 156.0} },
    { {39.0, 216.0}, {92.0, 162.0} },
    { {31.0, 224.0}, {89.0, 166.0} }
};


static const double volts_per_div[] = {
    [HANTEK_VDIV_2MV]   = 0.002,
    [HANTEK_VDIV_5MV]   = 0.005,
    [HANTEK_VDIV_10MV]  = 0.010,
    [HANTEK_VDIV_20MV]  = 0.020,
    [HANTEK_VDIV_50MV]  = 0.050,
    [HANTEK_VDIV_100MV] = 0.100,
    [HANTEK_VDIV_200MV] = 0.200,
    [HANTEK_VDIV_500MV] = 0.500,
    [HANTEK_VDIV_1V]    = 1.000,
    [HANTEK_VDIV_2V]    = 2.000,
    [HANTEK_VDIV_5V]    = 5.000,
    [HANTEK_VDIV_10V]   = 10.000
};


static int mode_index(uint8_t mode)
{
    switch (mode) {
    case 1: return 0;
    case 2: return 1;
    case 4: return 2;
    default: return -1;
    }
}


static bool valid_vdiv(hantek_vdiv_t vdiv)
{
    return (unsigned)vdiv <
        sizeof(volts_per_div) /
        sizeof(volts_per_div[0]);
}


static bool is_narrow_range(hantek_vdiv_t vdiv)
{
    return vdiv == HANTEK_VDIV_50MV ||
           vdiv == HANTEK_VDIV_500MV ||
           vdiv == HANTEK_VDIV_5V;
}


double hantek_scaling_counts_per_div(uint8_t mode)
{
    int index = mode_index(mode);

    if (index < 0)
        return NAN;

    return counts_per_div[index];
}


double hantek_scaling_zero_code(
    uint8_t position,
    hantek_vdiv_t vdiv,
    uint8_t mode)
{
    int index = mode_index(mode);

    if (index < 0 || !valid_vdiv(vdiv))
        return NAN;

    const zero_range_t *range =
        &zero_ranges[index][is_narrow_range(vdiv)];

    return range->lo +
           (double)position *
           (range->hi - range->lo) / 255.0;
}


int hantek_scaling_init(
    hantek_scaling_t *scaling,
    const hantek_channel_config_t *config,
    uint8_t mode)
{
    if (scaling == NULL || config == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (mode_index(mode) < 0 ||
        !valid_vdiv(config->vdiv))
        return HANTEK_ERR_INVALID_PARAMETER;

    scaling->zero_code =
        hantek_scaling_zero_code(
            config->position,
            config->vdiv,
            mode);

    scaling->volts_per_count =
        volts_per_div[config->vdiv] /
        hantek_scaling_counts_per_div(mode);

    return HANTEK_OK;
}


double hantek_scaling_adc_to_voltage(
    const hantek_scaling_t *scaling,
    uint8_t code)
{
    return ((double)code - scaling->zero_code) *
           scaling->volts_per_count;
}

int hantek_scaling_init_calibrated(
    hantek_scaling_t *scaling,
    const hantek_channel_config_t *config,
    uint8_t mode,
    const hantek_vertical_calibration_t *calibration)
{
    /*
     * Initialize reference scaling coefficients.
     */

    int rc = hantek_scaling_init(
        scaling, config, mode);

    if (rc != HANTEK_OK)
        return rc;

    /*
     * No experimental calibration available.
     */

    if (calibration == NULL)
        return HANTEK_OK;

    /*
     * Apply experimental offset calibration.
     */

    if (calibration->offset_valid &&
        config->position >= calibration->position_min &&
        config->position <= calibration->position_max) {

        scaling->zero_code =
            calibration->zero_intercept +
            calibration->zero_slope *
            (double)config->position;
    }

    /*
     * Apply experimental gain calibration.
     */

    if (calibration->gain_valid) {

        scaling->volts_per_count =
            calibration->volts_per_count;
    }

    return HANTEK_OK;
}

int hantek_scaling_voltage_to_adc(
    const hantek_scaling_t *scaling,
    double voltage,
    uint8_t *code)
{
    if (!scaling || !code)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (!isfinite(voltage) ||
        !isfinite(scaling->zero_code) ||
        !isfinite(scaling->volts_per_count) ||
        scaling->volts_per_count <= 0.0)
        return HANTEK_ERR_INVALID_PARAMETER;

    double raw =
        scaling->zero_code +
        voltage / scaling->volts_per_count;

    raw = round(raw);

    if (!isfinite(raw) ||
        raw < 0.0 || raw > 255.0)
        return HANTEK_ERR_INVALID_PARAMETER;

    *code = (uint8_t)raw;

    return HANTEK_OK;
}

int hantek_scaling_prepare_channel(
    const hantek_config_t *config,
    const hantek_vertical_calibration_table_t *calibration,
    unsigned channel,
    hantek_scaling_t *scaling)
{
    if (!config ||
        !scaling ||
        channel >= HANTEK_MAX_CHANNELS)
        return HANTEK_ERR_INVALID_PARAMETER;

    const hantek_channel_config_t *ch_cfg =
        &config->channels[channel];

    if (!ch_cfg->enabled)
        return HANTEK_ERR_INVALID_PARAMETER;

    uint8_t mode =
        hantek_config_channel_mode(config);

    const hantek_vertical_calibration_t *entry =
        hantek_vertical_calibration_get(
            calibration,
            channel,
            ch_cfg->vdiv,
            mode);

    return hantek_scaling_init_calibrated(
        scaling,
        ch_cfg,
        mode,
        entry);
}


