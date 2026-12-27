#include <string.h>
#include <math.h>

#include "zero_correction.h"
#include "hantek_error.h"


static int mode_to_index(uint8_t mode)
{
    switch (mode) {

        case 1:
            return 0;

        case 2:
            return 1;

        case 4:
            return 2;

        default:
            return -1;
    }
}


static bool valid_indices(
    unsigned channel,
    hantek_vdiv_t vdiv,
    uint8_t mode)
{
    return
        channel < HANTEK_MAX_CHANNELS &&
        (unsigned)vdiv < HANTEK_VDIV_COUNT &&
        mode_to_index(mode) >= 0;
}


void hantek_zero_correction_init(
    hantek_zero_correction_t *zero)
{
    if (zero != NULL)
        memset(zero, 0, sizeof(*zero));
}


int hantek_zero_correction_set(
    hantek_zero_correction_t *zero,
    unsigned channel,
    hantek_vdiv_t vdiv,
    uint8_t mode,
    bool bandwidth_limit,
    double correction)
{
    if (zero == NULL ||
        !valid_indices(channel, vdiv, mode) ||
        !isfinite(correction) ||
        fabs(correction) > 255.0)

        return HANTEK_ERR_INVALID_PARAMETER;

    int index = mode_to_index(mode);

    hantek_zero_entry_t *entry =
        &zero->entries[channel][vdiv][index]
                      [bandwidth_limit];

    entry->correction = correction;
    entry->valid = true;

    return HANTEK_OK;
}


int hantek_zero_correction_clear(
    hantek_zero_correction_t *zero,
    unsigned channel,
    hantek_vdiv_t vdiv,
    uint8_t mode,
    bool bandwidth_limit)
{
    if (zero == NULL ||
        !valid_indices(channel, vdiv, mode))

        return HANTEK_ERR_INVALID_PARAMETER;

    int index = mode_to_index(mode);

    zero->entries[channel][vdiv][index]
                 [bandwidth_limit] =
        (hantek_zero_entry_t){0};

    return HANTEK_OK;
}


int hantek_zero_correction_get(
    const hantek_zero_correction_t *zero,
    unsigned channel,
    hantek_vdiv_t vdiv,
    uint8_t mode,
    bool bandwidth_limit,
    double *correction)
{
    if (zero == NULL ||
        correction == NULL ||
        !valid_indices(channel, vdiv, mode))

        return HANTEK_ERR_INVALID_PARAMETER;

    int index = mode_to_index(mode);

    const hantek_zero_entry_t *entry =
        &zero->entries[channel][vdiv][index]
                      [bandwidth_limit];

    if (!entry->valid)
        return HANTEK_ERR_INVALID_STATE;

    *correction = entry->correction;

    return HANTEK_OK;
}


int hantek_zero_correction_apply(
    const hantek_zero_correction_t *zero,
    unsigned channel,
    hantek_vdiv_t vdiv,
    uint8_t mode,
    bool bandwidth_limit,
    hantek_scaling_t *scaling)
{
    if (zero == NULL ||
        scaling == NULL ||
        !valid_indices(channel, vdiv, mode))

        return HANTEK_ERR_INVALID_PARAMETER;

    int index = mode_to_index(mode);

    const hantek_zero_entry_t *entry =
        &zero->entries[channel][vdiv][index]
                      [bandwidth_limit];

    if (entry->valid)
        scaling->zero_code += entry->correction;

    return HANTEK_OK;
}


unsigned hantek_zero_correction_count(
    const hantek_zero_correction_t *zero)
{
    if (!zero)
        return 0;

    unsigned count = 0;

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        for (unsigned v = 0;
             v < HANTEK_VDIV_COUNT; v++) {

            for (unsigned m = 0;
                 m < HANTEK_ADC_MODE_COUNT; m++) {

                for (unsigned bw = 0;
                     bw < HANTEK_BW_MODE_COUNT;
                     bw++) {

                    if (zero->entries[ch][v][m][bw].valid)
                        count++;
                }
            }
        }
    }

    return count;
}
