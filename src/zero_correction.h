#ifndef HANTEK_ZERO_CORRECTION_H
#define HANTEK_ZERO_CORRECTION_H

#include <stdbool.h>
#include <stdint.h>

#include "hantek_types.h"
#include "vertical_calibration.h"

#define HANTEK_BW_MODE_COUNT 2

typedef struct {
    double correction;
    bool valid;
} hantek_zero_entry_t;


typedef struct {
    hantek_zero_entry_t entries
        [HANTEK_MAX_CHANNELS]
        [HANTEK_VDIV_COUNT]
        [HANTEK_ADC_MODE_COUNT]
        [HANTEK_BW_MODE_COUNT];
} hantek_zero_correction_t;


void hantek_zero_correction_init(
    hantek_zero_correction_t *zero);


int hantek_zero_correction_set(
    hantek_zero_correction_t *zero,
    unsigned channel,
    hantek_vdiv_t vdiv,
    uint8_t mode,
    bool bandwidth_limit,
    double correction);


int hantek_zero_correction_clear(
    hantek_zero_correction_t *zero,
    unsigned channel,
    hantek_vdiv_t vdiv,
    uint8_t mode,
    bool bandwidth_limit);


int hantek_zero_correction_get(
    const hantek_zero_correction_t *zero,
    unsigned channel,
    hantek_vdiv_t vdiv,
    uint8_t mode,
    bool bandwidth_limit,
    double *correction);


int hantek_zero_correction_apply(
    const hantek_zero_correction_t *zero,
    unsigned channel,
    hantek_vdiv_t vdiv,
    uint8_t mode,
    bool bandwidth_limit,
    hantek_scaling_t *scaling);


unsigned hantek_zero_correction_count(
    const hantek_zero_correction_t *zero);

#endif
