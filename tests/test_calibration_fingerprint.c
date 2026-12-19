#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <inttypes.h>

#include "calibration_fingerprint.h"
#include "hantek_error.h"


#define CHECK(condition)                         \
    do {                                         \
        if (!(condition)) {                      \
            fprintf(stderr,                      \
                "FAIL: %s:%d: %s\n",             \
                __FILE__, __LINE__, #condition);  \
            exit(EXIT_FAILURE);                  \
        }                                        \
    } while (0)


static uint64_t get_fingerprint(
    const hantek_vertical_calibration_table_t *table)
{
    uint64_t fingerprint;

    CHECK(hantek_calibration_fingerprint(
        table,
        &fingerprint) == HANTEK_OK);

    return fingerprint;
}


static hantek_vertical_calibration_t make_entry(void)
{
    return (hantek_vertical_calibration_t) {

        .zero_intercept = 28.0,
        .zero_slope = 0.78,

        .position_min = 0,
        .position_max = 255,

        .offset_valid = true,
        .gain_valid = false
    };
}


static void set_entry(
    hantek_vertical_calibration_table_t *table,
    const hantek_vertical_calibration_t *entry)
{
    CHECK(hantek_vertical_calibration_set(
        table,
        0,
        HANTEK_VDIV_100MV,
        4,
        entry) == HANTEK_OK);
}

static void test_deterministic(void)
{
    hantek_vertical_calibration_table_t table;

    hantek_vertical_calibration_init(&table);

    uint64_t a = get_fingerprint(&table);
    uint64_t b = get_fingerprint(&table);

    CHECK(a == b);

    printf(
        "Reference baseline: %016" PRIx64 "\n",
        a);

    puts("PASS: deterministic fingerprint");
}

static void test_equivalent_tables(void)
{
    hantek_vertical_calibration_table_t a;
    hantek_vertical_calibration_table_t b;

    hantek_vertical_calibration_init(&a);
    hantek_vertical_calibration_init(&b);

    hantek_vertical_calibration_t entry =
        make_entry();

    set_entry(&a, &entry);
    set_entry(&b, &entry);

    CHECK(get_fingerprint(&a) ==
          get_fingerprint(&b));

    puts("PASS: equivalent tables");
}

static void test_changed_offset(void)
{
    hantek_vertical_calibration_table_t table;

    hantek_vertical_calibration_init(&table);

    hantek_vertical_calibration_t entry =
        make_entry();

    set_entry(&table, &entry);

    uint64_t before = get_fingerprint(&table);

    entry.zero_intercept += 1.0;

    set_entry(&table, &entry);

    uint64_t after = get_fingerprint(&table);

    CHECK(before != after);

    puts("PASS: changed offset");
}

static void test_changed_slope(void)
{
    hantek_vertical_calibration_table_t table;

    hantek_vertical_calibration_init(&table);

    hantek_vertical_calibration_t entry =
        make_entry();

    set_entry(&table, &entry);

    uint64_t before = get_fingerprint(&table);

    entry.zero_slope += 0.01;

    set_entry(&table, &entry);

    CHECK(before != get_fingerprint(&table));

    puts("PASS: changed slope");
}

static void test_gain_independence(void)
{
    hantek_vertical_calibration_table_t table;

    hantek_vertical_calibration_init(&table);

    hantek_vertical_calibration_t entry =
        make_entry();

    set_entry(&table, &entry);

    uint64_t before = get_fingerprint(&table);

    entry.gain_valid = true;
    entry.volts_per_count = 0.004;

    set_entry(&table, &entry);

    CHECK(before == get_fingerprint(&table));

    puts("PASS: gain independence");
}

static void test_reference_fallback(void)
{
    hantek_vertical_calibration_table_t table;

    hantek_vertical_calibration_init(&table);

    uint64_t reference = get_fingerprint(&table);

    hantek_vertical_calibration_t entry =
        make_entry();

    entry.position_min = 0;
    entry.position_max = 100;

    set_entry(&table, &entry);

    CHECK(reference == get_fingerprint(&table));

    entry.position_max = 200;

    set_entry(&table, &entry);

    CHECK(reference != get_fingerprint(&table));

    puts("PASS: reference fallback");
}

static void test_invalid_parameters(void)
{
    hantek_vertical_calibration_table_t table;

    hantek_vertical_calibration_init(&table);

    uint64_t fingerprint = 123;

    CHECK(hantek_calibration_fingerprint(
        NULL,
        &fingerprint) ==
        HANTEK_ERR_INVALID_PARAMETER);

    CHECK(fingerprint == 123);

    CHECK(hantek_calibration_fingerprint(
        &table,
        NULL) ==
        HANTEK_ERR_INVALID_PARAMETER);

    puts("PASS: invalid parameters");
}

int main(void)
{
    test_deterministic();
    test_equivalent_tables();
    test_changed_offset();
    test_changed_slope();
    test_gain_independence();
    test_reference_fallback();
    test_invalid_parameters();

    puts("\nAll fingerprint tests passed.");

    return EXIT_SUCCESS;
}

