#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <locale.h>
#include <unistd.h>

#include "zero_csv.h"
#include "hantek_error.h"


#define TEST_SERIAL "64C23442"
#define TEST_TIMESTAMP INT64_C(1797590000)
#define TEST_FINGERPRINT UINT64_C(0x123456789abcdef0)

#define CHECK(condition)                                  \
    do {                                                  \
        if (!(condition)) {                               \
            fprintf(stderr,                               \
                "FAIL: %s:%d: %s\n",                      \
                __FILE__, __LINE__, #condition);           \
            exit(EXIT_FAILURE);                           \
        }                                                 \
    } while (0)


static char filename[] =
    "/tmp/hantek-zero-test-XXXXXX";


static const uint8_t modes[] = {
    1, 2, 4
};


static const char valid_header[] =
    "HANTEK_RUNTIME_ZERO,3\n"
    "serial,64C23442\n"
    "timestamp,1797590000\n"
    "baseline,123456789abcdef0\n"
    "channel,mode,vdiv,bandwidth_limit,correction\n";

static void write_file(const char *content)
{
    FILE *file = fopen(filename, "w");

    CHECK(file != NULL);
    CHECK(fputs(content, file) >= 0);
    CHECK(fclose(file) == 0);
}


static void write_records(const char *records)
{
    FILE *file = fopen(filename, "w");

    CHECK(file != NULL);
    CHECK(fputs(valid_header, file) >= 0);
    CHECK(fputs(records, file) >= 0);
    CHECK(fclose(file) == 0);
}


static void set_entry(
    hantek_zero_correction_t *table,
    unsigned channel,
    hantek_vdiv_t vdiv,
    uint8_t mode,
    bool bandwidth_limit,
    double correction)
{
    CHECK(hantek_zero_correction_set(
        table,
        channel,
        vdiv,
        mode,
        bandwidth_limit,
        correction) == HANTEK_OK);
}


static void check_entry(
    const hantek_zero_correction_t *table,
    unsigned channel,
    hantek_vdiv_t vdiv,
    uint8_t mode,
    bool bandwidth_limit,
    double expected)
{
    double actual;

    CHECK(hantek_zero_correction_get(
        table,
        channel,
        vdiv,
        mode,
        bandwidth_limit,
        &actual) == HANTEK_OK);

    CHECK(actual == expected);
}


static void check_tables_equal(
    const hantek_zero_correction_t *a,
    const hantek_zero_correction_t *b)
{
    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        for (unsigned v = 0;
             v < HANTEK_VDIV_COUNT; v++) {

            for (unsigned m = 0;
                 m < HANTEK_ADC_MODE_COUNT; m++) {

                for (unsigned bw = 0;
                     bw < HANTEK_BW_MODE_COUNT; bw++) {

                    double x;
                    double y;

                    int rx = hantek_zero_correction_get(
                        a, ch, (hantek_vdiv_t)v,
                        modes[m], bw != 0, &x);

                    int ry = hantek_zero_correction_get(
                        b, ch, (hantek_vdiv_t)v,
                        modes[m], bw != 0, &y);

                    CHECK(rx == ry);

                    if (rx == HANTEK_OK)
                        CHECK(x == y);
                    else
                        CHECK(rx == HANTEK_ERR_INVALID_STATE);
                }
            }
        }
    }
}

static void test_partial_round_trip(void)
{
    hantek_zero_correction_t source;
    hantek_zero_correction_t loaded;

    hantek_zero_correction_init(&source);
    hantek_zero_correction_init(&loaded);

    set_entry(
        &source, 0, HANTEK_VDIV_2MV,
        4, false, -19.957496123456789);

    set_entry(
        &source, 1, HANTEK_VDIV_100MV,
        2, true, 0.12345678901234567);

    set_entry(
        &source, 3, HANTEK_VDIV_10V,
        1, false, 0.0);

    set_entry(
        &source, 0, HANTEK_VDIV_2MV,
        4, true, 5.125);

    CHECK(hantek_zero_csv_save(
        filename,
        TEST_SERIAL,
        TEST_TIMESTAMP,
        TEST_FINGERPRINT,
        &source) == HANTEK_OK);

    int64_t timestamp = 0;

    CHECK(hantek_zero_csv_load(
        filename,
        TEST_SERIAL,
        TEST_FINGERPRINT,
        &timestamp,
        &loaded) == HANTEK_OK);

    CHECK(timestamp == TEST_TIMESTAMP);

    check_tables_equal(&source, &loaded);

    puts("PASS: partial round trip");
}


static void test_full_round_trip(void)
{
    hantek_zero_correction_t source;
    hantek_zero_correction_t loaded;

    hantek_zero_correction_init(&source);
    hantek_zero_correction_init(&loaded);

    unsigned records = 0;

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        for (unsigned v = 0;
             v < HANTEK_VDIV_COUNT; v++) {

            for (unsigned m = 0;
                 m < HANTEK_ADC_MODE_COUNT; m++) {

                for (unsigned bw = 0;
                     bw < HANTEK_BW_MODE_COUNT; bw++) {

                    double correction =
                        ((double)records - 144.0) / 7.0;

                    set_entry(
                        &source,
                        ch,
                        (hantek_vdiv_t)v,
                        modes[m],
                        bw != 0,
                        correction);

                    records++;
                }
            }
        }
    }

    CHECK(records == 288);

    CHECK(hantek_zero_csv_save(
        filename,
        TEST_SERIAL,
        TEST_TIMESTAMP,
        TEST_FINGERPRINT,
        &source) == HANTEK_OK);

    int64_t timestamp = 0;

    CHECK(hantek_zero_csv_load(
        filename,
        TEST_SERIAL,
        TEST_FINGERPRINT,
        &timestamp,
        &loaded) == HANTEK_OK);

    CHECK(timestamp == TEST_TIMESTAMP);

    check_tables_equal(&source, &loaded);

    puts("PASS: full round trip");
}

static void test_empty_table(void)
{
    hantek_zero_correction_t table;

    hantek_zero_correction_init(&table);

    CHECK(hantek_zero_csv_save(
        filename,
        TEST_SERIAL,
        TEST_TIMESTAMP,
        TEST_FINGERPRINT,
        &table) ==
        HANTEK_ERR_INCOMPLETE_CALIBRATION);

    puts("PASS: empty table");
}


static void test_serial_mismatch(void)
{
    hantek_zero_correction_t table;

    hantek_zero_correction_init(&table);

    write_records("1,4,2mV,0,-12.5\n");

    int64_t timestamp = 0;

    CHECK(hantek_zero_csv_load(
        filename,
        "12345678",
        TEST_FINGERPRINT,
        &timestamp,
        &table) == HANTEK_ERR_SERIAL_MISMATCH);

    puts("PASS: serial mismatch");
}


static void test_unsupported_version(void)
{
    hantek_zero_correction_t table;

    hantek_zero_correction_init(&table);

    write_file(
        "HANTEK_RUNTIME_ZERO,1\n"
        "serial,64C23442\n"
        "timestamp,1797590000\n"
        "channel,mode,vdiv,correction\n"
        "1,4,2mV,-12.5\n");

    int64_t timestamp = 0;

    CHECK(hantek_zero_csv_load(
        filename,
        TEST_SERIAL,
        TEST_FINGERPRINT,
        &timestamp,
        &table) ==
        HANTEK_ERR_UNSUPPORTED_VERSION);

    puts("PASS: unsupported version");
}


static void test_duplicate_record(void)
{
    hantek_zero_correction_t table;

    hantek_zero_correction_init(&table);

    write_records(
        "1,4,2mV,0,-12.5\n"
        "1,4,2mV,0,-13.5\n");

    int64_t timestamp = 0;

    CHECK(hantek_zero_csv_load(
        filename,
        TEST_SERIAL,
        TEST_FINGERPRINT,
        &timestamp,
        &table) == HANTEK_ERR_FILE_FORMAT);

    /* Same channel, mode and range, but duplicate BW ON key. */
    write_records(
        "1,4,2mV,0,-12.5\n"
        "1,4,2mV,1,-13.5\n"
        "1,4,2mV,1,-14.5\n");

    CHECK(hantek_zero_csv_load(
        filename,
        TEST_SERIAL,
        TEST_FINGERPRINT,
        &timestamp,
        &table) == HANTEK_ERR_FILE_FORMAT);

    CHECK(timestamp == 0);
    CHECK(hantek_zero_correction_count(&table) == 0);

    puts("PASS: duplicate record");
}


static void test_invalid_records(void)
{
    static const char *cases[] = {

        /* Invalid channel. */
        "0,4,2mV,0,1.0\n",
        "5,4,2mV,0,1.0\n",
        "-1,4,2mV,0,1.0\n",

        /* Invalid ADC mode. */
        "1,0,2mV,0,1.0\n",
        "1,3,2mV,0,1.0\n",
        "1,8,2mV,0,1.0\n",

        /* Invalid voltage range. */
        "1,4,3mV,0,1.0\n",
        "1,4,100V,0,1.0\n",

        /* Invalid bandwidth setting. */
        "1,4,2mV,2,1.0\n",
        "1,4,2mV,-1,1.0\n",
        "1,4,2mV,on,1.0\n",
        "1,4,2mV,,1.0\n",
        "1,4,2mV,01,1.0\n",
        "1,4,2mV, 1,1.0\n",

        /* Invalid correction. */
        "1,4,2mV,0,256.0\n",
        "1,4,2mV,0,-256.0\n",
        "1,4,2mV,0,nan\n",
        "1,4,2mV,0,inf\n",
        "1,4,2mV,0,-inf\n",
        "1,4,2mV,0,abc\n",
        "1,4,2mV,0,1e999\n",

        /* Integer overflow. */
        "999999999999999999999,4,2mV,0,1.0\n",

        /* Invalid record structure. */
        "1,4,2mV\n",
        "1,4,2mV,1.0\n",
        "1,4,2mV,0,\n",
        "1,4,2mV,0,1.0,extra\n",
        "1,4,2mV,0,1.0garbage\n"
    };

    hantek_zero_correction_t table;

    hantek_zero_correction_init(&table);

    for (size_t i = 0;
         i < sizeof(cases) / sizeof(cases[0]);
         i++) {

        write_records(cases[i]);

        int64_t timestamp = 0;

        CHECK(hantek_zero_csv_load(
            filename,
            TEST_SERIAL,
            TEST_FINGERPRINT,
            &timestamp,
            &table) == HANTEK_ERR_FILE_FORMAT);
    }

    printf("PASS: invalid records (%zu cases)\n",
        sizeof(cases) / sizeof(cases[0]));
}

static void test_invalid_headers(void)
{
    static const char *cases[] = {

        "INVALID_FORMAT,1\n",

        "HANTEK_RUNTIME_ZERO,3\n",

        "HANTEK_RUNTIME_ZERO,3\n"
        "serial,\n",

        "HANTEK_RUNTIME_ZERO,3\n"
        "serial,64C23442\n"
        "timestamp,0\n",

        "HANTEK_RUNTIME_ZERO,3\n"
        "serial,64C23442\n"
        "timestamp,-100\n",

        "HANTEK_RUNTIME_ZERO,3\n"
        "serial,64C23442\n"
        "timestamp,abc\n",

        /* Missing baseline */

        "HANTEK_RUNTIME_ZERO,3\n"
        "serial,64C23442\n"
        "timestamp,1797590000\n"
        "channel,mode,vdiv,bandwidth_limit,correction\n",

        /* Invalid column names */

        "HANTEK_RUNTIME_ZERO,3\n"
        "serial,64C23442\n"
        "timestamp,1797590000\n"
        "baseline,123456789abcdef0\n"
        "invalid,column,names\n"
    };

    hantek_zero_correction_t table;

    hantek_zero_correction_init(&table);

    for (size_t i = 0;
         i < sizeof(cases) / sizeof(cases[0]);
         i++) {

        write_file(cases[i]);

        int64_t timestamp = 0;

        int rc = hantek_zero_csv_load(
            filename,
            TEST_SERIAL,
            TEST_FINGERPRINT,
            &timestamp,
            &table);

        if (rc != HANTEK_ERR_FILE_FORMAT) {

            fprintf(stderr,
                "Invalid header case %zu: "
                "returned %d, expected %d\n",
                i + 1,
                rc,
                HANTEK_ERR_FILE_FORMAT);
        }

        CHECK(rc == HANTEK_ERR_FILE_FORMAT);
    }

    printf("PASS: invalid headers (%zu cases)\n",
        sizeof(cases) / sizeof(cases[0]));
}


static void test_empty_file(void)
{
    hantek_zero_correction_t table;

    hantek_zero_correction_init(&table);

    int64_t timestamp = 0;

    write_file("");

    CHECK(hantek_zero_csv_load(
        filename,
        TEST_SERIAL,
        TEST_FINGERPRINT,
        &timestamp,
        &table) == HANTEK_ERR_FILE_FORMAT);

    write_records("");

    int rc = hantek_zero_csv_load(
          filename,
          TEST_SERIAL,
          TEST_FINGERPRINT,
          &timestamp,
          &table);

    fprintf(stderr,
          "Empty records: returned %d, expected %d\n",
          rc,
          HANTEK_ERR_INCOMPLETE_CALIBRATION);

    CHECK(rc == HANTEK_ERR_INCOMPLETE_CALIBRATION);

    puts("PASS: empty file");
}

static void test_transactional_load(void)
{
    hantek_zero_correction_t table;

    hantek_zero_correction_init(&table);

    set_entry(
        &table, 0, HANTEK_VDIV_2MV,
        4, false, 12.5);

    set_entry(
        &table, 3, HANTEK_VDIV_10V,
        1, true, -3.25);

    hantek_zero_correction_t original = table;

    int64_t timestamp = 123456789;

    /*
     * Two valid records followed by
     * an invalid record.
     */

    write_records(
        "1,4,2mV,0,-100.0\n"
        "2,4,5mV,1,50.0\n"
        "5,4,2mV,0,1.0\n");

    CHECK(hantek_zero_csv_load(
        filename,
        TEST_SERIAL,
        TEST_FINGERPRINT,
        &timestamp,
        &table) == HANTEK_ERR_FILE_FORMAT);

    CHECK(timestamp == 123456789);

    check_tables_equal(&original, &table);

    puts("PASS: transactional loading");
}

static void test_transactional_save(void)
{
    hantek_zero_correction_t original;
    hantek_zero_correction_t empty;
    hantek_zero_correction_t loaded;

    hantek_zero_correction_init(&original);
    hantek_zero_correction_init(&empty);
    hantek_zero_correction_init(&loaded);

    set_entry(
        &original, 0, HANTEK_VDIV_2MV,
        4, false, -12.5);

    CHECK(hantek_zero_csv_save(
        filename,
        TEST_SERIAL,
        TEST_TIMESTAMP,
        TEST_FINGERPRINT,
        &original) == HANTEK_OK);

    /*
     * Attempt to replace a valid file
     * with an empty calibration table.
     */

    CHECK(hantek_zero_csv_save(
        filename,
        TEST_SERIAL,
        TEST_TIMESTAMP + 100,
        TEST_FINGERPRINT,
        &empty) ==
        HANTEK_ERR_INCOMPLETE_CALIBRATION);

    int64_t timestamp = 0;

    CHECK(hantek_zero_csv_load(
        filename,
        TEST_SERIAL,
        TEST_FINGERPRINT,
        &timestamp,
        &loaded) == HANTEK_OK);

    CHECK(timestamp == TEST_TIMESTAMP);

    check_tables_equal(&original, &loaded);

    puts("PASS: transactional saving");
}

static void test_replacement_policy(void)
{
    hantek_zero_correction_t table;

    hantek_zero_correction_init(&table);

    set_entry(
        &table, 0, HANTEK_VDIV_2MV,
        4, false, 10.0);

    set_entry(
        &table, 1, HANTEK_VDIV_5MV,
        2, false, 20.0);

    set_entry(
        &table, 3, HANTEK_VDIV_10V,
        1, false, 30.0);

    write_records("1,4,2mV,0,-15.0\n");

    int64_t timestamp = 0;

    CHECK(hantek_zero_csv_load(
        filename,
        TEST_SERIAL,
        TEST_FINGERPRINT,
        &timestamp,
        &table) == HANTEK_OK);

    CHECK(timestamp == TEST_TIMESTAMP);

    check_entry(
        &table, 0, HANTEK_VDIV_2MV,
        4, false, -15.0);

    double correction;

    CHECK(hantek_zero_correction_get(
        &table, 1, HANTEK_VDIV_5MV,
        2, false, &correction) ==
        HANTEK_ERR_INVALID_STATE);

    CHECK(hantek_zero_correction_get(
        &table, 3, HANTEK_VDIV_10V,
        1, false, &correction) ==
        HANTEK_ERR_INVALID_STATE);

    puts("PASS: replacement policy");
}

static void test_invalid_parameters(void)
{
    hantek_zero_correction_t table;

    hantek_zero_correction_init(&table);

    int64_t timestamp = 0;

    CHECK(hantek_zero_csv_save(
          NULL, TEST_SERIAL,
          TEST_TIMESTAMP, TEST_FINGERPRINT, &table) ==
          HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_csv_save(
        "", TEST_SERIAL,
        TEST_TIMESTAMP, TEST_FINGERPRINT, &table) ==
        HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_csv_save(
        filename, NULL,
        TEST_TIMESTAMP, TEST_FINGERPRINT, &table) ==
        HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_csv_save(
        filename, "INVALID,SERIAL",
        TEST_TIMESTAMP, TEST_FINGERPRINT, &table) ==
        HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_csv_save(
             filename, TEST_SERIAL, -1,
             TEST_FINGERPRINT, &table) == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_csv_save(
        filename, TEST_SERIAL,
        TEST_TIMESTAMP, TEST_FINGERPRINT, NULL) ==
        HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_csv_load(
        NULL, TEST_SERIAL,
        TEST_FINGERPRINT, &timestamp, &table) ==
        HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_csv_load(
        filename, NULL,
        TEST_FINGERPRINT, &timestamp, &table) ==
        HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_csv_load(
        filename, TEST_SERIAL,
        TEST_FINGERPRINT, NULL, &table) ==
        HANTEK_ERR_INVALID_PARAMETER);

    //CHECK(hantek_zero_csv_load(
    //    filename, TEST_SERIAL,
    //    TEST_FINGERPRINT, &timestamp, &table) ==
    //    HANTEK_ERR_INVALID_PARAMETER);

    puts("PASS: invalid parameters");
}


static void test_missing_file(void)
{
    hantek_zero_correction_t table;

    hantek_zero_correction_init(&table);

    CHECK(unlink(filename) == 0);

    int64_t timestamp = 0;

    CHECK(hantek_zero_csv_load(
        filename,
        TEST_SERIAL,
        TEST_FINGERPRINT,
        &timestamp,
        &table) == HANTEK_ERR_FILE_IO);

    puts("PASS: missing file");
}

static void test_baseline_mismatch(void)
{
    hantek_zero_correction_t table;

    hantek_zero_correction_init(&table);

    CHECK(hantek_zero_correction_set(
        &table,
        0,
        HANTEK_VDIV_100MV,
        4,
        false, 7.5) == HANTEK_OK);

    int64_t timestamp = TEST_TIMESTAMP;

    write_records("1,4,2mV,0,-12.5\n");

    CHECK(hantek_zero_csv_load(
        filename,
        TEST_SERIAL,
        TEST_FINGERPRINT ^ UINT64_C(1),
        &timestamp,
        &table) == HANTEK_ERR_BASELINE_MISMATCH);

    /* Verify that the timestamp was preserved. */

    CHECK(timestamp == TEST_TIMESTAMP);

    /* Verify that the existing correction was preserved. */

    double correction = 0.0;

    CHECK(hantek_zero_correction_get(
        &table,
        0,
        HANTEK_VDIV_100MV,
        4,
        false, &correction) == HANTEK_OK);

    CHECK(correction == 7.5);

    /* Verify that no new entries were added. */

    CHECK(hantek_zero_correction_count(&table) == 1);

    puts("PASS: baseline mismatch and transactional load");
}

static void test_invalid_baselines(void)
{
    static const char *cases[] = {

        "baseline,\n",

        "baseline,123456789abcdef\n",

        "baseline,123456789abcdef00\n",

        "baseline,123456789abcdefg\n",

        "baseline,0x3456789abcdef0\n",

        "baseline, 123456789abcdef0\n",

        "baseline,123456789abcdef0 \n",

        "invalid,123456789abcdef0\n"
    };

    hantek_zero_correction_t table;

    hantek_zero_correction_init(&table);

    for (size_t i = 0;
         i < sizeof(cases) / sizeof(cases[0]);
         i++) {

        FILE *file = fopen(filename, "w");

        CHECK(file != NULL);

        CHECK(fputs(
            "HANTEK_RUNTIME_ZERO,3\n"
            "serial,64C23442\n"
            "timestamp,1797590000\n",
            file) >= 0);

        CHECK(fputs(cases[i], file) >= 0);

        CHECK(fputs(
            "channel,mode,vdiv,bandwidth_limit,correction\n"
            "1,4,2mV,0,-12.5\n",
            file) >= 0);

        CHECK(fclose(file) == 0);

        int64_t timestamp = 0;

        int rc = hantek_zero_csv_load(
            filename,
            TEST_SERIAL,
            TEST_FINGERPRINT,
            &timestamp,
            &table);

        if (rc != HANTEK_ERR_FILE_FORMAT) {
            fprintf(stderr,
                "Invalid baseline case %zu: "
                "returned %d, expected %d\n",
                i + 1,
                rc,
                HANTEK_ERR_FILE_FORMAT);
        }

        CHECK(rc == HANTEK_ERR_FILE_FORMAT);

        CHECK(timestamp == 0);

        CHECK(hantek_zero_correction_count(
            &table) == 0);
    }

    printf("PASS: invalid baselines (%zu cases)\n",
        sizeof(cases) / sizeof(cases[0]));
}

static void test_valid_baselines(void)
{
    static const struct {
        const char *line;
        uint64_t fingerprint;
    } cases[] = {

        {
            "baseline,123456789abcdef0\n",
            TEST_FINGERPRINT
        },

        {
            "baseline,123456789ABCDEF0\n",
            TEST_FINGERPRINT
        },

        {
            "baseline,0000000000000000\n",
            UINT64_C(0)
        },

        {
            "baseline,ffffffffffffffff\n",
            UINT64_MAX
        }
    };

    for (size_t i = 0;
         i < sizeof(cases) / sizeof(cases[0]);
         i++) {

        hantek_zero_correction_t table;

        hantek_zero_correction_init(&table);

        FILE *file = fopen(filename, "w");

        CHECK(file != NULL);

        CHECK(fputs(
            "HANTEK_RUNTIME_ZERO,3\n"
            "serial,64C23442\n"
            "timestamp,1797590000\n",
            file) >= 0);

        CHECK(fputs(cases[i].line, file) >= 0);

        CHECK(fputs(
            "channel,mode,vdiv,bandwidth_limit,correction\n"
            "1,4,2mV,0,-12.5\n",
            file) >= 0);

        CHECK(fclose(file) == 0);

        int64_t timestamp = 0;

        CHECK(hantek_zero_csv_load(
            filename,
            TEST_SERIAL,
            cases[i].fingerprint,
            &timestamp,
            &table) == HANTEK_OK);

        CHECK(timestamp == INT64_C(1797590000));

        CHECK(hantek_zero_correction_count(
            &table) == 1);

        double correction = 0.0;

        CHECK(hantek_zero_correction_get(
            &table,
            0,
            HANTEK_VDIV_2MV,
            4,
            false, &correction) == HANTEK_OK);

        CHECK(correction == -12.5);
    }

    printf("PASS: valid baselines (%zu cases)\n",
        sizeof(cases) / sizeof(cases[0]));
}

static void test_legacy_version(void)
{
    hantek_zero_correction_t table;

    hantek_zero_correction_init(&table);

    set_entry(&table, 0, HANTEK_VDIV_2MV,
              4, true, 42.0);

    write_file(
        "HANTEK_RUNTIME_ZERO,2\n"
        "serial,64C23442\n"
        "timestamp,1797590000\n"
        "baseline,123456789abcdef0\n"
        "channel,mode,vdiv,correction\n"
        "1,4,2mV,-12.5\n"
        "2,2,100mV,3.25\n");

    int64_t timestamp = 0;

    CHECK(hantek_zero_csv_load(
        filename, TEST_SERIAL, TEST_FINGERPRINT,
        &timestamp, &table) == HANTEK_OK);

    CHECK(timestamp == TEST_TIMESTAMP);
    CHECK(hantek_zero_correction_count(&table) == 2);

    check_entry(&table, 0, HANTEK_VDIV_2MV,
                4, false, -12.5);
    check_entry(&table, 1, HANTEK_VDIV_100MV,
                2, false, 3.25);

    double correction;
    CHECK(hantek_zero_correction_get(
        &table, 0, HANTEK_VDIV_2MV,
        4, true, &correction) == HANTEK_ERR_INVALID_STATE);

    /* Save a migrated table in version 3. */
    CHECK(hantek_zero_csv_save(
        filename, TEST_SERIAL, timestamp,
        TEST_FINGERPRINT, &table) == HANTEK_OK);

    FILE *file = fopen(filename, "r");
    CHECK(file != NULL);
    char line[256];
    CHECK(fgets(line, sizeof(line), file) != NULL);
    CHECK(strcmp(line, "HANTEK_RUNTIME_ZERO,3\n") == 0);
    CHECK(fclose(file) == 0);

    hantek_zero_correction_t loaded;
    hantek_zero_correction_init(&loaded);

    CHECK(hantek_zero_csv_load(
        filename, TEST_SERIAL, TEST_FINGERPRINT,
        &timestamp, &loaded) == HANTEK_OK);

    check_tables_equal(&table, &loaded);

    puts("PASS: version 2 migration");
}

static void test_version_column_mismatch(void)
{
    const char *cases[] = {
        "HANTEK_RUNTIME_ZERO,2\n"
        "serial,64C23442\n"
        "timestamp,1797590000\n"
        "baseline,123456789abcdef0\n"
        "channel,mode,vdiv,bandwidth_limit,correction\n"
        "1,4,2mV,0,-12.5\n",

        "HANTEK_RUNTIME_ZERO,3\n"
        "serial,64C23442\n"
        "timestamp,1797590000\n"
        "baseline,123456789abcdef0\n"
        "channel,mode,vdiv,correction\n"
        "1,4,2mV,-12.5\n"
    };

    hantek_zero_correction_t table;
    hantek_zero_correction_init(&table);

    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        write_file(cases[i]);
        int64_t timestamp = 0;
        CHECK(hantek_zero_csv_load(
            filename, TEST_SERIAL, TEST_FINGERPRINT,
            &timestamp, &table) == HANTEK_ERR_FILE_FORMAT);
        CHECK(timestamp == 0);
        CHECK(hantek_zero_correction_count(&table) == 0);
    }

    puts("PASS: version/column mismatch");
}


/*
 * Run under a comma-decimal locale. Check the active locale after
 * successful and failing operations, as well as exact CSV bytes.
 */
static void check_locale_round_trip(void)
{
    locale_t original = uselocale((locale_t)0);

    CHECK(original != (locale_t)0);
    CHECK(strcmp(localeconv()->decimal_point, ",") == 0);

    hantek_zero_correction_t source, loaded;
    hantek_zero_correction_init(&source);
    hantek_zero_correction_init(&loaded);

    set_entry(&source, 0, HANTEK_VDIV_2MV, 4, false, -12.5);
    set_entry(&source, 1, HANTEK_VDIV_5MV, 2, true, 3.125);

    /* A known C-format file must load under the caller's locale. */
    write_records("1,4,2mV,0,-12.5\n2,2,5mV,1,3.125\n");

    int64_t timestamp = 0;
    CHECK(hantek_zero_csv_load(
        filename, TEST_SERIAL, TEST_FINGERPRINT,
        &timestamp, &loaded) == HANTEK_OK);
    CHECK(timestamp == TEST_TIMESTAMP);
    check_tables_equal(&source, &loaded);
    CHECK(uselocale((locale_t)0) == original);
    CHECK(strcmp(localeconv()->decimal_point, ",") == 0);

    /* Loading and saving must not modify the calling thread's locale. */
    CHECK(hantek_zero_csv_save(
        filename, TEST_SERIAL, TEST_TIMESTAMP,
        TEST_FINGERPRINT, &source) == HANTEK_OK);
    CHECK(uselocale((locale_t)0) == original);
    CHECK(strcmp(localeconv()->decimal_point, ",") == 0);

    FILE *file = fopen(filename, "r");
    CHECK(file != NULL);
    char line[256];

    for (unsigned i = 0; i < 5; i++)
        CHECK(fgets(line, sizeof(line), file) != NULL);

    /* The serializer orders records by ADC mode, then V/div and CH. */
    CHECK(fgets(line, sizeof(line), file) != NULL);
    CHECK(strcmp(line, "2,2,5mV,1,3.125\n") == 0);
    CHECK(fgets(line, sizeof(line), file) != NULL);
    CHECK(strcmp(line, "1,4,2mV,0,-12.5\n") == 0);
    CHECK(fgets(line, sizeof(line), file) == NULL);
    CHECK(feof(file));
    CHECK(fclose(file) == 0);

    hantek_zero_correction_init(&loaded);
    CHECK(hantek_zero_csv_load(
        filename, TEST_SERIAL, TEST_FINGERPRINT,
        &timestamp, &loaded) == HANTEK_OK);
    check_tables_equal(&source, &loaded);
    CHECK(uselocale((locale_t)0) == original);
    CHECK(strcmp(localeconv()->decimal_point, ",") == 0);

    /* Comma decimals are not valid calibration records. */
    write_records("1,4,2mV,0,-12,5\n");
    CHECK(hantek_zero_csv_load(
        filename, TEST_SERIAL, TEST_FINGERPRINT,
        &timestamp, &loaded) == HANTEK_ERR_FILE_FORMAT);
    CHECK(timestamp == TEST_TIMESTAMP);
    check_tables_equal(&source, &loaded);
    CHECK(uselocale((locale_t)0) == original);
    CHECK(strcmp(localeconv()->decimal_point, ",") == 0);

    CHECK(hantek_zero_csv_save(
        NULL, TEST_SERIAL, TEST_TIMESTAMP,
        TEST_FINGERPRINT, &source) == HANTEK_ERR_INVALID_PARAMETER);
    CHECK(uselocale((locale_t)0) == original);
    CHECK(strcmp(localeconv()->decimal_point, ",") == 0);
}


static void test_numeric_locale(void)
{
    static const char *const candidates[] = {
        "de_DE.UTF-8", "ru_RU.UTF-8", "fr_FR.UTF-8",
        "de_DE.utf8", "ru_RU.utf8", "fr_FR.utf8",
        "de_DE", "ru_RU", "fr_FR"
    };

    /* Tests are single-threaded; only the test changes global locale. */
    const char *current = setlocale(LC_NUMERIC, NULL);
    CHECK(current != NULL);
    char *saved = strdup(current);
    CHECK(saved != NULL);
    CHECK(uselocale((locale_t)0) == LC_GLOBAL_LOCALE);

    const char *selected = NULL;
    for (unsigned i = 0;
         i < sizeof(candidates) / sizeof(candidates[0]); i++) {

        if (setlocale(LC_NUMERIC, candidates[i]) &&
            strcmp(localeconv()->decimal_point, ",") == 0) {

            selected = candidates[i];
            break;
        }
    }

    if (selected) {

        const char *active = setlocale(LC_NUMERIC, NULL);
        CHECK(active != NULL);
        char *expected = strdup(active);
        CHECK(expected != NULL);

        check_locale_round_trip();
        CHECK(strcmp(setlocale(LC_NUMERIC, NULL), expected) == 0);
        free(expected);
        puts("PASS: CSV under global comma-decimal locale");

    } else {

        puts("SKIP: no comma-decimal locale installed");
    }

    CHECK(setlocale(LC_NUMERIC, saved) != NULL);

    if (selected) {

        locale_t local = newlocale(
            LC_NUMERIC_MASK, selected, (locale_t)0);
        CHECK(local != (locale_t)0);

        locale_t previous = uselocale(local);
        CHECK(previous == LC_GLOBAL_LOCALE);

        check_locale_round_trip();
        CHECK(strcmp(setlocale(LC_NUMERIC, NULL), saved) == 0);

        CHECK(uselocale(previous) == local);
        freelocale(local);

        puts("PASS: CSV under explicit thread-local comma-decimal locale");
    }

    free(saved);
}


int main(void)
{
    int fd = mkstemp(filename);

    CHECK(fd >= 0);
    CHECK(close(fd) == 0);

    test_partial_round_trip();
    test_full_round_trip();

    test_empty_table();
    test_serial_mismatch();
    test_unsupported_version();
    test_duplicate_record();
    test_invalid_records();
    test_invalid_headers();
    test_empty_file();

    test_transactional_load();
    test_transactional_save();
    test_replacement_policy();

    test_invalid_parameters();
    test_baseline_mismatch();
    test_invalid_baselines();
    test_valid_baselines();
    test_legacy_version();
    test_version_column_mismatch();
    test_numeric_locale();



    /*
     * Run last because it removes
     * the temporary test file.
     */

    test_missing_file();

    puts("\nAll zero CSV tests passed.");

    return EXIT_SUCCESS;
}

