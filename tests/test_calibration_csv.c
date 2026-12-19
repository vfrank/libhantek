#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "calibration_csv.h"
#include "hantek_error.h"

#define CHECK(expr) do {                         \
    if (!(expr)) {                               \
        fprintf(stderr,                         \
                "CHECK failed: %s (%s:%d)\n",    \
                #expr, __FILE__, __LINE__);       \
        exit(EXIT_FAILURE);                     \
    }                                           \
} while (0)


static hantek_vertical_calibration_table_t table;

static char filename[] = "/tmp/hantek_cal_XXXXXX";


static const char header[] =
    "channel,mode,vdiv,zero_intercept,zero_slope,"
    "position_min,position_max,rms_error,max_residual";


static const char *const ranges[] = {
    "2mV", "5mV", "10mV", "20mV",
    "50mV", "100mV", "200mV", "500mV",
    "1V", "2V", "5V", "10V"
};

static const unsigned modes[] = {1, 2, 4};


static FILE *open_csv(void)
{
    FILE *file = fopen(filename, "w");

    CHECK(file != NULL);

    return file;
}


static void write_valid_csv(unsigned limit)
{
    FILE *file = open_csv();

    fprintf(file, "%s\n", header);

    unsigned count = 0;

    for (unsigned ch = 0; ch < 4; ch++) {
        for (unsigned v = 0; v < 12; v++) {
            for (unsigned m = 0; m < 3; m++) {

                if (count >= limit)
                    goto done;

                count++;

                fprintf(file,
                    "%u,%u,%s,%u.0,0.78,0,255,0.1,0.2\n",
                    ch + 1,
                    modes[m],
                    ranges[v],
                    count);
            }
        }
    }

done:

    CHECK(fclose(file) == 0);
}


static void write_invalid_csv(const char *record)
{
    FILE *file = open_csv();

    fprintf(file, "%s\n", header);
    fprintf(file, "%s\n", record);

    CHECK(fclose(file) == 0);
}


static void test_valid_file(void)
{
    hantek_vertical_calibration_init(&table);

    write_valid_csv(144);

    CHECK(hantek_calibration_csv_load_offset(
        filename, &table
    ) == HANTEK_OK);

    unsigned count = 0;

    for (unsigned ch = 0; ch < 4; ch++) {
        for (unsigned v = 0; v < 12; v++) {
            for (unsigned m = 0; m < 3; m++) {

                const hantek_vertical_calibration_t *entry =
                    hantek_vertical_calibration_get(
                        &table, ch, v, modes[m]);

                CHECK(entry != NULL);
                CHECK(entry->offset_valid);
                CHECK(!entry->gain_valid);

                CHECK(entry->zero_intercept == ++count);
                CHECK(entry->zero_slope == 0.78);

                CHECK(entry->position_min == 0);
                CHECK(entry->position_max == 255);
            }
        }
    }

    CHECK(count == 144);
}


static void test_missing_file(void)
{
    CHECK(unlink(filename) == 0);

    CHECK(hantek_calibration_csv_load_offset(
        filename, &table
    ) == HANTEK_ERR_FILE_IO);
}


static void test_invalid_header(void)
{
    FILE *file = open_csv();

    fprintf(file, "invalid,header\n");

    CHECK(fclose(file) == 0);

    CHECK(hantek_calibration_csv_load_offset(
        filename, &table
    ) == HANTEK_ERR_FILE_FORMAT);
}


static void test_incomplete_file(void)
{
    write_valid_csv(143);

    CHECK(hantek_calibration_csv_load_offset(
        filename, &table
    ) == HANTEK_ERR_INCOMPLETE_CALIBRATION);
}


static void test_duplicate_record(void)
{
    write_valid_csv(144);

    FILE *file = fopen(filename, "a");

    CHECK(file != NULL);

    fprintf(file,
        "1,1,2mV,28.0,0.78,0,255,0.1,0.2\n");

    CHECK(fclose(file) == 0);

    CHECK(hantek_calibration_csv_load_offset(
        filename, &table
    ) == HANTEK_ERR_FILE_FORMAT);
}


static void test_invalid_records(void)
{
    static const char *const records[] = {

        /* Invalid channel. */
        "0,1,2mV,28,0.78,0,255,0.1,0.2",
        "5,1,2mV,28,0.78,0,255,0.1,0.2",

        /* Invalid ADC mode. */
        "1,3,2mV,28,0.78,0,255,0.1,0.2",

        /* Invalid voltage range. */
        "1,1,3mV,28,0.78,0,255,0.1,0.2",

        /* Invalid intercept. */
        "1,1,2mV,nan,0.78,0,255,0.1,0.2",

        /* Invalid slope. */
        "1,1,2mV,28,0,0,255,0.1,0.2",
        "1,1,2mV,28,-1,0,255,0.1,0.2",
        "1,1,2mV,28,inf,0,255,0.1,0.2",

        /* Invalid position interval. */
        "1,1,2mV,28,0.78,192,64,0.1,0.2",
        "1,1,2mV,28,0.78,0,256,0.1,0.2",

        /* Invalid fitting errors. */
        "1,1,2mV,28,0.78,0,255,-1,0.2",
        "1,1,2mV,28,0.78,0,255,0.1,nan",

        /* Missing field. */
        "1,1,2mV,28,0.78,0,255,0.1",

        /* Extra field. */
        "1,1,2mV,28,0.78,0,255,0.1,0.2,123"
    };

    for (unsigned i = 0;
         i < sizeof(records) / sizeof(records[0]);
         i++) {

        write_invalid_csv(records[i]);

        CHECK(hantek_calibration_csv_load_offset(
            filename, &table
        ) == HANTEK_ERR_FILE_FORMAT);
    }
}


static void test_transaction(void)
{
    hantek_vertical_calibration_init(&table);

    write_valid_csv(144);

    CHECK(hantek_calibration_csv_load_offset(
        filename, &table
    ) == HANTEK_OK);

    unsigned char snapshot[sizeof(table)];

    memcpy(snapshot, &table, sizeof(table));

    /* Attempt to load an incomplete table. */

    write_valid_csv(143);

    CHECK(hantek_calibration_csv_load_offset(
        filename, &table
    ) == HANTEK_ERR_INCOMPLETE_CALIBRATION);

    CHECK(memcmp(snapshot, &table, sizeof(table)) == 0);

    /* Attempt to load malformed data. */

    write_invalid_csv(
        "1,1,2mV,999,-1,0,255,0.1,0.2");

    CHECK(hantek_calibration_csv_load_offset(
        filename, &table
    ) == HANTEK_ERR_FILE_FORMAT);

    CHECK(memcmp(snapshot, &table, sizeof(table)) == 0);
}


static void test_gain_preservation(void)
{
    hantek_vertical_calibration_init(&table);

    hantek_vertical_calibration_t entry = {
        .volts_per_count = 0.004,
        .gain_valid = true
    };

    CHECK(hantek_vertical_calibration_set(
        &table, 0, HANTEK_VDIV_100MV, 4, &entry
    ) == HANTEK_OK);

    write_valid_csv(144);

    CHECK(hantek_calibration_csv_load_offset(
        filename, &table
    ) == HANTEK_OK);

    const hantek_vertical_calibration_t *result =
        hantek_vertical_calibration_get(
            &table, 0, HANTEK_VDIV_100MV, 4);

    CHECK(result != NULL);

    CHECK(result->offset_valid);
    CHECK(result->gain_valid);

    CHECK(result->volts_per_count == 0.004);
    CHECK(result->zero_slope == 0.78);
}


int main(void)
{
    int fd = mkstemp(filename);

    CHECK(fd >= 0);
    CHECK(close(fd) == 0);

    test_valid_file();
    test_missing_file();
    test_invalid_header();
    test_incomplete_file();
    test_duplicate_record();
    test_invalid_records();
    test_transaction();
    test_gain_preservation();

    CHECK(unlink(filename) == 0);

    printf("All 8 CSV calibration test groups passed.\n");

    return EXIT_SUCCESS;
}
