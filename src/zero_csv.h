#ifndef HANTEK_ZERO_CSV_H
#define HANTEK_ZERO_CSV_H

#include <stdint.h>

#include "zero_correction.h"


int hantek_zero_csv_save(
    const char *filename,
    const char *serial,
    int64_t timestamp,
    uint64_t fingerprint,
    const hantek_zero_correction_t *zero);


int hantek_zero_csv_load(
    const char *filename,
    const char *expected_serial,
    uint64_t expected_fingerprint,
    int64_t *timestamp,
    hantek_zero_correction_t *zero);

#endif
