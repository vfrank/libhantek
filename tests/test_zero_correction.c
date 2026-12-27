#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#include "zero_correction.h"
#include "hantek_error.h"

#define CHECK(expr)                             \
    do {                                        \
        if (!(expr)) {                          \
            fprintf(stderr,                     \
                "%s:%d: CHECK failed: %s\n",     \
                __FILE__, __LINE__, #expr);       \
            exit(EXIT_FAILURE);                 \
        }                                       \
    } while (0)

#define CHECK_DOUBLE(a, b) \
    CHECK(fabs((a) - (b)) < 1e-9)

static const uint8_t modes[] = {1, 2, 4};


/* Verify initial state of all entries. */

static void test_init(void)
{
    hantek_zero_correction_t zero;

    hantek_zero_correction_init(&zero);

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        for (unsigned v = 0;
             v < HANTEK_VDIV_COUNT; v++) {

            for (unsigned m = 0;
                 m < HANTEK_ADC_MODE_COUNT; m++) {
                for (unsigned bw = 0;
                     bw < HANTEK_BW_MODE_COUNT; bw++) {

                    double correction;

                    CHECK(hantek_zero_correction_get(
                        &zero, ch, (hantek_vdiv_t)v,
                        modes[m], bw != 0, &correction)
                        == HANTEK_ERR_INVALID_STATE);

                    CHECK(!zero.entries[ch][v][m][bw].valid);

                    CHECK_DOUBLE(
                        zero.entries[ch][v][m][bw].correction,
                        0.0);
                }
            }
        }
    }

    printf("test_init: PASS\n");
}


/* Verify basic set/get operations. */

static void test_set_get(void)
{
    hantek_zero_correction_t zero;

    double correction;

    hantek_zero_correction_init(&zero);

    CHECK(hantek_zero_correction_set(
        &zero, 0, HANTEK_VDIV_2MV, 4, false, -26.5)
        == HANTEK_OK);

    CHECK(hantek_zero_correction_get(
        &zero, 0, HANTEK_VDIV_2MV, 4, false, &correction)
        == HANTEK_OK);

    CHECK_DOUBLE(correction, -26.5);

    printf("test_set_get: PASS\n");
}


/* Generate a unique value for each table entry. */

static double entry_value(
    unsigned ch,
    unsigned v,
    unsigned m,
    unsigned bw)
{
    return 0.5 * (
        (((ch * HANTEK_VDIV_COUNT + v)
            * HANTEK_ADC_MODE_COUNT + m)
            * HANTEK_BW_MODE_COUNT + bw) + 1u);
}


/* Verify independence of all 288 entries. */

static void test_all_entries(void)
{
    hantek_zero_correction_t zero;

    hantek_zero_correction_init(&zero);

    /* Populate the entire table. */

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        for (unsigned v = 0;
             v < HANTEK_VDIV_COUNT; v++) {

            for (unsigned m = 0;
                 m < HANTEK_ADC_MODE_COUNT; m++) {
                for (unsigned bw = 0;
                     bw < HANTEK_BW_MODE_COUNT; bw++) {

                    CHECK(hantek_zero_correction_set(
                        &zero,
                        ch,
                        (hantek_vdiv_t)v,
                        modes[m], bw != 0,
                        entry_value(ch, v, m, bw))
                        == HANTEK_OK);
                }
            }
        }
    }

    /* Read back and verify every entry. */

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        for (unsigned v = 0;
             v < HANTEK_VDIV_COUNT; v++) {

            for (unsigned m = 0;
                 m < HANTEK_ADC_MODE_COUNT; m++) {
                for (unsigned bw = 0;
                     bw < HANTEK_BW_MODE_COUNT; bw++) {

                    double correction;

                    CHECK(hantek_zero_correction_get(
                        &zero,
                        ch,
                        (hantek_vdiv_t)v,
                        modes[m], bw != 0,
                        &correction)
                        == HANTEK_OK);

                    CHECK_DOUBLE(
                        correction,
                        entry_value(ch, v, m, bw));
                }
            }
        }
    }

    CHECK(hantek_zero_correction_count(&zero) == 288);

    printf("test_all_entries: PASS\n");
}


/* Clearing one entry must not affect others. */

static void test_clear(void)
{
    hantek_zero_correction_t zero;

    double correction;

    hantek_zero_correction_init(&zero);

    CHECK(hantek_zero_correction_set(
        &zero, 0, HANTEK_VDIV_2MV, 4, false, -26.0)
        == HANTEK_OK);

    CHECK(hantek_zero_correction_set(
        &zero, 0, HANTEK_VDIV_5MV, 4, false, -12.0)
        == HANTEK_OK);

    CHECK(hantek_zero_correction_set(
        &zero, 0, HANTEK_VDIV_2MV, 2, false, -10.0)
        == HANTEK_OK);

    CHECK(hantek_zero_correction_set(
        &zero, 1, HANTEK_VDIV_2MV, 4, false, -5.0)
        == HANTEK_OK);

    CHECK(hantek_zero_correction_clear(
        &zero, 0, HANTEK_VDIV_2MV, 4, false)
        == HANTEK_OK);

    CHECK(hantek_zero_correction_get(
        &zero, 0, HANTEK_VDIV_2MV, 4, false, &correction)
        == HANTEK_ERR_INVALID_STATE);

    /* Another voltage range. */

    CHECK(hantek_zero_correction_get(
        &zero, 0, HANTEK_VDIV_5MV, 4, false, &correction)
        == HANTEK_OK);

    CHECK_DOUBLE(correction, -12.0);

    /* Another ADC mode. */

    CHECK(hantek_zero_correction_get(
        &zero, 0, HANTEK_VDIV_2MV, 2, false, &correction)
        == HANTEK_OK);

    CHECK_DOUBLE(correction, -10.0);

    /* Another channel. */

    CHECK(hantek_zero_correction_get(
        &zero, 1, HANTEK_VDIV_2MV, 4, false, &correction)
        == HANTEK_OK);

    CHECK_DOUBLE(correction, -5.0);

    printf("test_clear: PASS\n");
}


/* Verify application to scaling coefficients. */

static void test_apply(void)
{
    hantek_zero_correction_t zero;

    hantek_scaling_t scaling = {
        .zero_code = 128.0,
        .volts_per_count = 0.004
    };

    hantek_zero_correction_init(&zero);

    CHECK(hantek_zero_correction_set(
        &zero, 0, HANTEK_VDIV_100MV, 4, false, -3.2)
        == HANTEK_OK);

    CHECK(hantek_zero_correction_apply(
        &zero, 0, HANTEK_VDIV_100MV, 4, false, &scaling)
        == HANTEK_OK);

    CHECK_DOUBLE(scaling.zero_code, 124.8);

    CHECK_DOUBLE(scaling.volts_per_count, 0.004);

    printf("test_apply: PASS\n");
}


/* Missing correction must preserve static scaling. */

static void test_apply_invalid_entry(void)
{
    hantek_zero_correction_t zero;

    hantek_scaling_t scaling = {
        .zero_code = 128.0,
        .volts_per_count = 0.004
    };

    hantek_zero_correction_init(&zero);

    CHECK(hantek_zero_correction_set(
        &zero, 0, HANTEK_VDIV_100MV, 4, false, -3.2)
        == HANTEK_OK);

    /* Apply to another voltage range. */

    CHECK(hantek_zero_correction_apply(
        &zero, 0, HANTEK_VDIV_200MV, 4, false, &scaling)
        == HANTEK_OK);

    CHECK_DOUBLE(scaling.zero_code, 128.0);

    /* Apply to another ADC mode. */

    CHECK(hantek_zero_correction_apply(
        &zero, 0, HANTEK_VDIV_100MV, 2, false, &scaling)
        == HANTEK_OK);

    CHECK_DOUBLE(scaling.zero_code, 128.0);

    CHECK_DOUBLE(scaling.volts_per_count, 0.004);

    printf("test_apply_invalid_entry: PASS\n");
}


/* Recalibration replaces the previous correction. */

static void test_replace(void)
{
    hantek_zero_correction_t zero;

    double correction;

    hantek_zero_correction_init(&zero);

    CHECK(hantek_zero_correction_set(
        &zero, 0, HANTEK_VDIV_2MV, 4, false, -26.5)
        == HANTEK_OK);

    CHECK(hantek_zero_correction_set(
        &zero, 0, HANTEK_VDIV_2MV, 4, false, -28.1)
        == HANTEK_OK);

    CHECK(hantek_zero_correction_get(
        &zero, 0, HANTEK_VDIV_2MV, 4, false, &correction)
        == HANTEK_OK);

    CHECK_DOUBLE(correction, -28.1);

    printf("test_replace: PASS\n");
}


/* Verify parameter validation. */

static void test_invalid_parameters(void)
{
    hantek_zero_correction_t zero;

    double correction;

    hantek_scaling_t scaling = {0};

    hantek_zero_correction_init(&zero);

    CHECK(hantek_zero_correction_set(
        NULL, 0, HANTEK_VDIV_2MV, 4, false, 1.0)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_correction_set(
        &zero, HANTEK_MAX_CHANNELS,
        HANTEK_VDIV_2MV, 4, false, 1.0)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_correction_set(
        &zero, 0,
        (hantek_vdiv_t)HANTEK_VDIV_COUNT, 4, false, 1.0)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_correction_set(
        &zero, 0, (hantek_vdiv_t)-1, 4, false, 1.0)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_correction_set(
        &zero, 0, HANTEK_VDIV_2MV, 3, false, 1.0)
        == HANTEK_ERR_INVALID_PARAMETER);

    const double invalid_values[] = {
        NAN, INFINITY, -INFINITY, 256.0, -256.0
    };

    for (unsigned i = 0;
         i < sizeof(invalid_values) /
             sizeof(invalid_values[0]); i++) {

        CHECK(hantek_zero_correction_set(
            &zero, 0, HANTEK_VDIV_2MV, 4, false,
            invalid_values[i])
            == HANTEK_ERR_INVALID_PARAMETER);
    }

    CHECK(hantek_zero_correction_get(
        &zero, 0, HANTEK_VDIV_2MV, 4, false, NULL)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_correction_get(
        &zero, 0, HANTEK_VDIV_2MV, 0, false, &correction)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_correction_clear(
        &zero, 0, HANTEK_VDIV_2MV, 3, false)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_correction_apply(
        &zero, 0, HANTEK_VDIV_2MV, 4, false, NULL)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_correction_apply(
        &zero, 0, HANTEK_VDIV_2MV, 8, false, &scaling)
        == HANTEK_ERR_INVALID_PARAMETER);

    printf("test_invalid_parameters: PASS\n");
}


/* Failed replacement must preserve previous value. */

static void test_failed_replacement(void)
{
    hantek_zero_correction_t zero;

    double correction;

    hantek_zero_correction_init(&zero);

    CHECK(hantek_zero_correction_set(
        &zero, 0, HANTEK_VDIV_2MV, 4, false, -26.5)
        == HANTEK_OK);

    CHECK(hantek_zero_correction_set(
        &zero, 0, HANTEK_VDIV_2MV, 4, false, NAN)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_correction_get(
        &zero, 0, HANTEK_VDIV_2MV, 4, false, &correction)
        == HANTEK_OK);

    CHECK_DOUBLE(correction, -26.5);

    printf("test_failed_replacement: PASS\n");
}


/* Reset must invalidate the entire table. */

static void test_reset(void)
{
    hantek_zero_correction_t zero;

    hantek_zero_correction_init(&zero);

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        for (unsigned v = 0;
             v < HANTEK_VDIV_COUNT; v++) {

            for (unsigned m = 0;
                 m < HANTEK_ADC_MODE_COUNT; m++) {
                for (unsigned bw = 0;
                     bw < HANTEK_BW_MODE_COUNT; bw++) {

                    CHECK(hantek_zero_correction_set(
                        &zero, ch, (hantek_vdiv_t)v,
                        modes[m], bw != 0, 10.0)
                        == HANTEK_OK);
                }
            }
        }
    }

    hantek_zero_correction_init(&zero);

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        for (unsigned v = 0;
             v < HANTEK_VDIV_COUNT; v++) {

            for (unsigned m = 0;
                 m < HANTEK_ADC_MODE_COUNT; m++) {
                for (unsigned bw = 0;
                     bw < HANTEK_BW_MODE_COUNT; bw++) {

                    double correction;

                    CHECK(hantek_zero_correction_get(
                        &zero, ch, (hantek_vdiv_t)v,
                        modes[m], bw != 0, &correction)
                        == HANTEK_ERR_INVALID_STATE);
                }
            }
        }
    }

    CHECK(hantek_zero_correction_count(&zero) == 0);

    printf("test_reset: PASS\n");
}

static void test_count(void)
{
    hantek_zero_correction_t table;

    hantek_zero_correction_init(&table);

    CHECK(hantek_zero_correction_count(
        &table) == 0);

    CHECK(hantek_zero_correction_count(
        NULL) == 0);

    CHECK(hantek_zero_correction_set(
        &table, 0, HANTEK_VDIV_2MV,
        4, false, 10.0) == HANTEK_OK);

    CHECK(hantek_zero_correction_count(
        &table) == 1);

    CHECK(hantek_zero_correction_set(
        &table, 0, HANTEK_VDIV_2MV,
        4, false, 20.0) == HANTEK_OK);

    CHECK(hantek_zero_correction_count(
        &table) == 1);

    CHECK(hantek_zero_correction_set(
        &table, 1, HANTEK_VDIV_10V,
        2, false, -5.0) == HANTEK_OK);

    CHECK(hantek_zero_correction_count(
        &table) == 2);

    CHECK(hantek_zero_correction_clear(
        &table, 0, HANTEK_VDIV_2MV,
        4, false) == HANTEK_OK);

    CHECK(hantek_zero_correction_count(
        &table) == 1);

    hantek_zero_correction_init(&table);

    CHECK(hantek_zero_correction_count(
        &table) == 0);

    puts("PASS: correction count");
}

static void test_bandwidth(void)
{
    hantek_zero_correction_t zero;
    double correction;
    hantek_scaling_t scaling = {128.0, 0.004};

    hantek_zero_correction_init(&zero);
    CHECK(hantek_zero_correction_set(
        &zero, 0, HANTEK_VDIV_2MV, 4, false, -10.0)
        == HANTEK_OK);
    CHECK(hantek_zero_correction_get(
        &zero, 0, HANTEK_VDIV_2MV, 4, true, &correction)
        == HANTEK_ERR_INVALID_STATE);
    CHECK(hantek_zero_correction_apply(
        &zero, 0, HANTEK_VDIV_2MV, 4, true, &scaling)
        == HANTEK_OK);
    CHECK_DOUBLE(scaling.zero_code, 128.0);

    CHECK(hantek_zero_correction_set(
        &zero, 0, HANTEK_VDIV_2MV, 4, true, -20.0)
        == HANTEK_OK);
    CHECK(hantek_zero_correction_count(&zero) == 2);
    CHECK(hantek_zero_correction_set(
        &zero, 0, HANTEK_VDIV_2MV, 4, true, -21.0)
        == HANTEK_OK);
    CHECK(hantek_zero_correction_count(&zero) == 2);
    CHECK(hantek_zero_correction_apply(
        &zero, 0, HANTEK_VDIV_2MV, 4, true, &scaling)
        == HANTEK_OK);
    CHECK_DOUBLE(scaling.zero_code, 107.0);
    CHECK_DOUBLE(scaling.volts_per_count, 0.004);
    scaling.zero_code = 128.0;
    CHECK(hantek_zero_correction_apply(
        &zero, 0, HANTEK_VDIV_2MV, 4, false, &scaling)
        == HANTEK_OK);
    CHECK_DOUBLE(scaling.zero_code, 118.0);
    CHECK_DOUBLE(scaling.volts_per_count, 0.004);
    CHECK(hantek_zero_correction_clear(
        &zero, 0, HANTEK_VDIV_2MV, 4, true)
        == HANTEK_OK);
    CHECK(hantek_zero_correction_count(&zero) == 1);
    CHECK(hantek_zero_correction_get(
        &zero, 0, HANTEK_VDIV_2MV, 4, true, &correction)
        == HANTEK_ERR_INVALID_STATE);
    CHECK(hantek_zero_correction_get(
        &zero, 0, HANTEK_VDIV_2MV, 4, false, &correction)
        == HANTEK_OK);
    CHECK_DOUBLE(correction, -10.0);
    puts("test_bandwidth: PASS");
}

int main(void)
{
    test_init();
    test_set_get();
    test_all_entries();
    test_clear();
    test_apply();
    test_apply_invalid_entry();
    test_replace();
    test_invalid_parameters();
    test_failed_replacement();
    test_reset();
    test_count();
    test_bandwidth();

    printf("\nAll zero correction tests passed\n");

    printf("Correction table size: %zu bytes\n",
        sizeof(hantek_zero_correction_t));

    return EXIT_SUCCESS;
}
