#include <stdio.h>
#include <stdlib.h>

#include "calibration_csv.h"
#include "vertical_calibration.h"
#include "hantek_error.h"

static hantek_vertical_calibration_table_t table;

static const uint8_t modes[] = {1, 2, 4};

static const char *const ranges[] = {
    "2mV", "5mV", "10mV", "20mV",
    "50mV", "100mV", "200mV", "500mV",
    "1V", "2V", "5V", "10V"
};


int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr,
            "Usage: %s offset_coefficients.csv\n",
            argv[0]);

        return EXIT_FAILURE;
    }

    hantek_vertical_calibration_init(&table);

    int rc = hantek_calibration_csv_load_offset(
        argv[1], &table);

    if (rc != HANTEK_OK) {
        fprintf(stderr,
            "Calibration loading failed: %d\n", rc);

        return EXIT_FAILURE;
    }

    unsigned offset_count = 0;
    unsigned gain_count = 0;
    unsigned restricted_count = 0;

    printf("Calibration file: %s\n\n", argv[1]);

    printf(
        "CH  Mode  Range   Intercept     Slope"
        "      Zero@128   Position\n");

    printf(
        "-------------------------------------"
        "--------------------------\n");

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {
        for (unsigned m = 0; m < HANTEK_ADC_MODE_COUNT; m++) {
            for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++) {

                const hantek_vertical_calibration_t *entry =
                    hantek_vertical_calibration_get(
                        &table, ch, v, modes[m]);

                if (entry == NULL)
                    return EXIT_FAILURE;

                if (entry->gain_valid)
                    gain_count++;

                if (!entry->offset_valid)
                    continue;

                offset_count++;

                if (entry->position_min != 0 ||
                    entry->position_max != 255)
                    restricted_count++;

                double zero = entry->zero_intercept +
                              entry->zero_slope * 128.0;

                printf(
                    "%2u  %4u  %5s  %10.6f  %9.6f"
                    "  %10.6f  %3u..%3u\n",
                    ch + 1,
                    modes[m],
                    ranges[v],
                    entry->zero_intercept,
                    entry->zero_slope,
                    zero,
                    entry->position_min,
                    entry->position_max);
            }
        }
    }

    printf("\n");
    printf("Valid offset records:   %u\n", offset_count);
    printf("Valid gain records:     %u\n", gain_count);
    printf("Restricted intervals:   %u\n", restricted_count);
    printf("Calibration table size: %zu bytes\n", sizeof(table));

    return EXIT_SUCCESS;
}
