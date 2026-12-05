#ifndef HANTEK_CALIBRATION_H
#define HANTEK_CALIBRATION_H

#include <stdbool.h>

#include "protocol.h"
#include "config.h"

typedef struct {
    uint16_t words[HANTEK_CAL_WORDS];
} hantek_calibration_t;


typedef struct {
    uint16_t words[HANTEK_AMP_WORDS + 1];
    bool valid;
} hantek_amp_calibration_t;


/* Read calibration tables from the device. */

int hantek_calibration_read(
    hantek_protocol_t *proto,
    hantek_calibration_t *cal
);

int hantek_amp_calibration_read(
    hantek_protocol_t *proto,
    hantek_amp_calibration_t *cal
);


/* Initialize amplitude calibration without correction. */

void hantek_amp_calibration_default(
    hantek_amp_calibration_t *cal
);


/* Calibration calculations. */

int hantek_calibration_position_word(
    const hantek_calibration_t *cal,
    unsigned ch,
    uint8_t v,
    uint8_t k,
    uint8_t position,
    uint16_t *word
);

int hantek_amp_calibration_trim(
    const hantek_amp_calibration_t *cal,
    unsigned ch,
    uint8_t v,
    uint8_t k,
    uint16_t *trim
);

/* Calibration apply. */

int hantek_amp_calibration_apply(
    hantek_protocol_t *proto,
    const hantek_amp_calibration_t *cal,
    const hantek_config_t *cfg
);

#endif
