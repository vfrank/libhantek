#ifndef HANTEK_CALIBRATION_CSV_H
#define HANTEK_CALIBRATION_CSV_H

#include "vertical_calibration.h"

int hantek_calibration_csv_load_offset(
    const char *filename,
    hantek_vertical_calibration_table_t *table);

#endif
