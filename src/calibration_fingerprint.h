#ifndef HANTEK_CALIBRATION_FINGERPRINT_H
#define HANTEK_CALIBRATION_FINGERPRINT_H

#include <stdint.h>

#include "vertical_calibration.h"


int hantek_calibration_fingerprint(
    const hantek_vertical_calibration_table_t *table,
    uint64_t *fingerprint);


#endif

