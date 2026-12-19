#include <stdio.h>
#include <string.h>
#include <math.h>

#include "calibration_csv.h"
#include "hantek_error.h"

#define CSV_LINE_SIZE 512

#define EXPECTED_RECORDS \
    (HANTEK_MAX_CHANNELS * \
     HANTEK_VDIV_COUNT * \
     HANTEK_ADC_MODE_COUNT)


static const char csv_header[] =
    "channel,mode,vdiv,zero_intercept,zero_slope,"
    "position_min,position_max,rms_error,max_residual";


static const char *const vdiv_names[] = {
    "2mV",
    "5mV",
    "10mV",
    "20mV",
    "50mV",
    "100mV",
    "200mV",
    "500mV",
    "1V",
    "2V",
    "5V",
    "10V"
};


static int parse_vdiv(
    const char *name,
    hantek_vdiv_t *vdiv)
{
    for (unsigned i = 0; i < HANTEK_VDIV_COUNT; i++) {

        if (strcmp(name, vdiv_names[i]) == 0) {

            *vdiv = (hantek_vdiv_t)i;

            return HANTEK_OK;
        }
    }

    return HANTEK_ERR_FILE_FORMAT;
}


static void strip_line_ending(char *line)
{
    line[strcspn(line, "\r\n")] = '\0';
}


static int parse_record(
    const char *line,
    hantek_vertical_calibration_table_t *table)
{
    unsigned channel;
    unsigned mode;

    unsigned position_min;
    unsigned position_max;

    char range_name[16];

    double intercept;
    double slope;
    double rms_error;
    double max_residual;

    int consumed = 0;

    int fields = sscanf(
        line,
        "%u,%u,%15[^,],%lf,%lf,%u,%u,%lf,%lf%n",
        &channel,
        &mode,
        range_name,
        &intercept,
        &slope,
        &position_min,
        &position_max,
        &rms_error,
        &max_residual,
        &consumed
    );

    if (fields != 9 || line[consumed] != '\0')
        return HANTEK_ERR_FILE_FORMAT;

    if (channel < 1 ||
        channel > HANTEK_MAX_CHANNELS)
        return HANTEK_ERR_FILE_FORMAT;

    if (mode != 1 && mode != 2 && mode != 4)
        return HANTEK_ERR_FILE_FORMAT;

    if (position_min > 255 ||
        position_max > 255 ||
        position_min >= position_max)
        return HANTEK_ERR_FILE_FORMAT;

    if (!isfinite(rms_error) ||
        !isfinite(max_residual) ||
        rms_error < 0.0 ||
        max_residual < 0.0)
        return HANTEK_ERR_FILE_FORMAT;

    hantek_vdiv_t vdiv;

    int rc = parse_vdiv(range_name, &vdiv);

    if (rc != HANTEK_OK)
        return rc;

    /* Convert CSV channel number to array index. */

    channel--;

    const hantek_vertical_calibration_t *existing =
        hantek_vertical_calibration_get(
            table, channel, vdiv, mode);

    if (existing == NULL)
        return HANTEK_ERR_FILE_FORMAT;

    /* Reject duplicate records. */

    if (existing->offset_valid)
        return HANTEK_ERR_FILE_FORMAT;

    hantek_vertical_calibration_t entry = {
        .zero_intercept = intercept,
        .zero_slope = slope,

        .volts_per_count = 0.0,

        .position_min = (uint8_t)position_min,
        .position_max = (uint8_t)position_max,

        .offset_valid = true,
        .gain_valid = false
    };

    rc = hantek_vertical_calibration_set(
        table, channel, vdiv, mode, &entry);

    if (rc != HANTEK_OK)
        return HANTEK_ERR_FILE_FORMAT;

    return HANTEK_OK;
}


int hantek_calibration_csv_load_offset(
    const char *filename,
    hantek_vertical_calibration_table_t *table)
{
    if (filename == NULL || table == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    FILE *file = fopen(filename, "r");

    if (file == NULL)
        return HANTEK_ERR_FILE_IO;

    hantek_vertical_calibration_table_t temporary;

    hantek_vertical_calibration_init(&temporary);

    char line[CSV_LINE_SIZE];

    unsigned records = 0;

    int rc = HANTEK_OK;

    /* Read and validate header. */

    if (fgets(line, sizeof(line), file) == NULL) {

        rc = ferror(file)
            ? HANTEK_ERR_FILE_IO
            : HANTEK_ERR_FILE_FORMAT;

        goto cleanup;
    }

    strip_line_ending(line);

    if (strcmp(line, csv_header) != 0) {

        rc = HANTEK_ERR_FILE_FORMAT;

        goto cleanup;
    }

    /* Read calibration records. */

    while (fgets(line, sizeof(line), file) != NULL) {

        if (strchr(line, '\n') == NULL && !feof(file)) {

            rc = HANTEK_ERR_FILE_FORMAT;

            goto cleanup;
        }

        strip_line_ending(line);

        if (line[0] == '\0')
            continue;

        rc = parse_record(line, &temporary);

        if (rc != HANTEK_OK)
            goto cleanup;

        records++;
    }

    if (ferror(file)) {

        rc = HANTEK_ERR_FILE_IO;

        goto cleanup;
    }

    if (records != EXPECTED_RECORDS) {

        rc = HANTEK_ERR_INCOMPLETE_CALIBRATION;

        goto cleanup;
    }

    /*
     * Commit offset calibration only.
     * Preserve any existing gain calibration.
     */

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {
        for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++) {
            for (unsigned m = 0; m < HANTEK_ADC_MODE_COUNT; m++) {

                hantek_vertical_calibration_t *dst =
                    &table->entries[ch][v][m];

                const hantek_vertical_calibration_t *src =
                    &temporary.entries[ch][v][m];

                dst->zero_intercept = src->zero_intercept;
                dst->zero_slope = src->zero_slope;

                dst->position_min = src->position_min;
                dst->position_max = src->position_max;

                dst->offset_valid = src->offset_valid;
            }
        }
    }

cleanup:

    fclose(file);

    return rc;
}
