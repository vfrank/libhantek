#include <string.h>
#include <math.h>

#include "vertical_calibration.h"
#include "hantek_error.h"


static int mode_to_index(uint8_t mode)
{
    switch (mode) {
        case 1: return 0;
        case 2: return 1;
        case 4: return 2;
        default: return -1;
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


void hantek_vertical_calibration_init(
    hantek_vertical_calibration_table_t *table)
{
    if (table == NULL)
        return;

    memset(table, 0, sizeof(*table));
}


int hantek_vertical_calibration_set(
    hantek_vertical_calibration_table_t *table,
    unsigned channel,
    hantek_vdiv_t vdiv,
    uint8_t mode,
    const hantek_vertical_calibration_t *entry)
{
    if (table == NULL || entry == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (!valid_indices(channel, vdiv, mode))
        return HANTEK_ERR_INVALID_PARAMETER;

    if (entry->offset_valid) {

        if (!isfinite(entry->zero_intercept) ||
            !isfinite(entry->zero_slope) ||
            entry->zero_slope <= 0.0 ||
            entry->position_min >= entry->position_max)
            return HANTEK_ERR_INVALID_PARAMETER;
    }

    if (entry->gain_valid) {

        if (!isfinite(entry->volts_per_count) ||
            entry->volts_per_count <= 0.0)
            return HANTEK_ERR_INVALID_PARAMETER;
    }

    int index = mode_to_index(mode);

    table->entries[channel][vdiv][index] = *entry;

    return HANTEK_OK;
}


const hantek_vertical_calibration_t *
hantek_vertical_calibration_get(
    const hantek_vertical_calibration_table_t *table,
    unsigned channel,
    hantek_vdiv_t vdiv,
    uint8_t mode)
{
    if (table == NULL)
        return NULL;

    if (!valid_indices(channel, vdiv, mode))
        return NULL;

    int index = mode_to_index(mode);

    return &table->entries[channel][vdiv][index];
}
