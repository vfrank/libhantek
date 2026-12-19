#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#include "vertical_calibration.h"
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


static hantek_vertical_calibration_t make_entry(void)
{
    return (hantek_vertical_calibration_t) {
        .zero_intercept = 28.0,
        .zero_slope = 0.78,

        .volts_per_count = 0.004,

        .position_min = 0,
        .position_max = 255,

        .offset_valid = true,
        .gain_valid = true
    };
}


static void test_init(void)
{
    hantek_vertical_calibration_init(&table);

    const uint8_t modes[] = {1, 2, 4};

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {
        for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++) {
            for (unsigned m = 0; m < 3; m++) {

                const hantek_vertical_calibration_t *entry =
                    hantek_vertical_calibration_get(
                        &table, ch, v, modes[m]);

                CHECK(entry != NULL);
                CHECK(!entry->offset_valid);
                CHECK(!entry->gain_valid);
            }
        }
    }
}


static void test_set_get(void)
{
    hantek_vertical_calibration_init(&table);

    hantek_vertical_calibration_t entry = make_entry();

    CHECK(hantek_vertical_calibration_set(
        &table, 0, HANTEK_VDIV_100MV, 4, &entry
    ) == HANTEK_OK);

    const hantek_vertical_calibration_t *result =
        hantek_vertical_calibration_get(
            &table, 0, HANTEK_VDIV_100MV, 4);

    CHECK(result != NULL);

    CHECK(result->offset_valid);
    CHECK(result->gain_valid);

    CHECK(result->zero_intercept == entry.zero_intercept);
    CHECK(result->zero_slope == entry.zero_slope);
    CHECK(result->volts_per_count == entry.volts_per_count);

    CHECK(result->position_min == entry.position_min);
    CHECK(result->position_max == entry.position_max);
}


static void test_table_independence(void)
{
    hantek_vertical_calibration_init(&table);

    const uint8_t modes[] = {1, 2, 4};

    unsigned id = 0;

    /* Write a unique value into every record. */

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {
        for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++) {
            for (unsigned m = 0; m < 3; m++) {

                hantek_vertical_calibration_t entry =
                    make_entry();

                entry.zero_intercept = ++id;

                CHECK(hantek_vertical_calibration_set(
                    &table, ch, v, modes[m], &entry
                ) == HANTEK_OK);
            }
        }
    }

    /* Verify that every record retained its value. */

    id = 0;

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {
        for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++) {
            for (unsigned m = 0; m < 3; m++) {

                const hantek_vertical_calibration_t *entry =
                    hantek_vertical_calibration_get(
                        &table, ch, v, modes[m]);

                CHECK(entry != NULL);
                CHECK(entry->zero_intercept == ++id);
            }
        }
    }

    CHECK(id == 144);
}


static void test_invalid_indices(void)
{
    hantek_vertical_calibration_t entry = make_entry();

    CHECK(hantek_vertical_calibration_set(
        &table, 4, HANTEK_VDIV_100MV, 4, &entry
    ) == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_vertical_calibration_set(
        &table, 0, (hantek_vdiv_t)12, 4, &entry
    ) == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_vertical_calibration_set(
        &table, 0, HANTEK_VDIV_100MV, 3, &entry
    ) == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_vertical_calibration_get(
        &table, 4, HANTEK_VDIV_100MV, 4
    ) == NULL);

    CHECK(hantek_vertical_calibration_get(
        &table, 0, (hantek_vdiv_t)12, 4
    ) == NULL);

    CHECK(hantek_vertical_calibration_get(
        &table, 0, HANTEK_VDIV_100MV, 3
    ) == NULL);

    CHECK(hantek_vertical_calibration_get(
        NULL, 0, HANTEK_VDIV_100MV, 4
    ) == NULL);
}


static void test_invalid_offset(void)
{
    hantek_vertical_calibration_t entry = make_entry();

    const double invalid_slopes[] = {
        0.0, -1.0, NAN, INFINITY
    };

    for (unsigned i = 0; i < 4; i++) {

        entry.zero_slope = invalid_slopes[i];

        CHECK(hantek_vertical_calibration_set(
            &table, 0, HANTEK_VDIV_100MV, 4, &entry
        ) == HANTEK_ERR_INVALID_PARAMETER);
    }

    entry = make_entry();
    entry.zero_intercept = NAN;

    CHECK(hantek_vertical_calibration_set(
        &table, 0, HANTEK_VDIV_100MV, 4, &entry
    ) == HANTEK_ERR_INVALID_PARAMETER);

    entry = make_entry();
    entry.position_min = 192;
    entry.position_max = 64;

    CHECK(hantek_vertical_calibration_set(
        &table, 0, HANTEK_VDIV_100MV, 4, &entry
    ) == HANTEK_ERR_INVALID_PARAMETER);
}


static void test_invalid_gain(void)
{
    hantek_vertical_calibration_t entry = make_entry();

    const double invalid_gains[] = {
        0.0, -1.0, NAN, INFINITY
    };

    for (unsigned i = 0; i < 4; i++) {

        entry.volts_per_count = invalid_gains[i];

        CHECK(hantek_vertical_calibration_set(
            &table, 0, HANTEK_VDIV_100MV, 4, &entry
        ) == HANTEK_ERR_INVALID_PARAMETER);
    }
}


static void test_independent_validity(void)
{
    hantek_vertical_calibration_init(&table);

    hantek_vertical_calibration_t entry = make_entry();

    /* Valid offset, unavailable gain. */

    entry.gain_valid = false;
    entry.volts_per_count = 0.0;

    CHECK(hantek_vertical_calibration_set(
        &table, 0, HANTEK_VDIV_100MV, 4, &entry
    ) == HANTEK_OK);

    const hantek_vertical_calibration_t *result =
        hantek_vertical_calibration_get(
            &table, 0, HANTEK_VDIV_100MV, 4);

    CHECK(result != NULL);
    CHECK(result->offset_valid);
    CHECK(!result->gain_valid);

    /* Valid gain, unavailable offset. */

    entry = make_entry();

    entry.offset_valid = false;
    entry.zero_intercept = 0.0;
    entry.zero_slope = 0.0;

    CHECK(hantek_vertical_calibration_set(
        &table, 0, HANTEK_VDIV_100MV, 4, &entry
    ) == HANTEK_OK);

    CHECK(!result->offset_valid);
    CHECK(result->gain_valid);
}


static void test_failed_modification(void)
{
    hantek_vertical_calibration_init(&table);

    hantek_vertical_calibration_t entry = make_entry();

    CHECK(hantek_vertical_calibration_set(
        &table, 0, HANTEK_VDIV_100MV, 4, &entry
    ) == HANTEK_OK);

    entry.zero_slope = -1.0;

    CHECK(hantek_vertical_calibration_set(
        &table, 0, HANTEK_VDIV_100MV, 4, &entry
    ) == HANTEK_ERR_INVALID_PARAMETER);

    const hantek_vertical_calibration_t *result =
        hantek_vertical_calibration_get(
            &table, 0, HANTEK_VDIV_100MV, 4);

    CHECK(result != NULL);
    CHECK(result->offset_valid);
    CHECK(result->zero_slope == 0.78);
}


int main(void)
{
    test_init();
    test_set_get();
    test_table_independence();
    test_invalid_indices();
    test_invalid_offset();
    test_invalid_gain();
    test_independent_validity();
    test_failed_modification();

    printf("All 8 vertical calibration tests passed.\n");

    return EXIT_SUCCESS;
}
