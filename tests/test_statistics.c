#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#include "statistics.h"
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


static void test_init(void)
{
    hantek_statistics_t stats;

    hantek_statistics_init(&stats);

    CHECK(stats.count == 0);

    CHECK_DOUBLE(stats.mean, 0.0);
    CHECK_DOUBLE(stats.m2, 0.0);

    CHECK(isnan(
        hantek_statistics_variance(&stats)));

    CHECK(isnan(
        hantek_statistics_stddev(&stats)));

    printf("test_init: PASS\n");
}


static void test_single_sample(void)
{
    hantek_statistics_t stats;

    hantek_statistics_init(&stats);

    CHECK(hantek_statistics_add(
        &stats, 128.0) == HANTEK_OK);

    CHECK(stats.count == 1);

    CHECK_DOUBLE(stats.mean, 128.0);
    CHECK_DOUBLE(stats.min, 128.0);
    CHECK_DOUBLE(stats.max, 128.0);

    CHECK_DOUBLE(
        hantek_statistics_stddev(&stats), 0.0);

    printf("test_single_sample: PASS\n");
}


static void test_constant_samples(void)
{
    hantek_statistics_t stats;

    hantek_statistics_init(&stats);

    for (unsigned i = 0; i < 4096; i++) {

        CHECK(hantek_statistics_add(
            &stats, 128.0) == HANTEK_OK);
    }

    CHECK(stats.count == 4096);

    CHECK_DOUBLE(stats.mean, 128.0);

    CHECK_DOUBLE(
        hantek_statistics_stddev(&stats), 0.0);

    printf("test_constant_samples: PASS\n");
}


static void test_known_distribution(void)
{
    hantek_statistics_t stats;

    const double values[] = {
        1.0, 2.0, 3.0, 4.0, 5.0
    };

    hantek_statistics_init(&stats);

    for (unsigned i = 0; i < 5; i++) {

        CHECK(hantek_statistics_add(
            &stats, values[i]) == HANTEK_OK);
    }

    CHECK(stats.count == 5);

    CHECK_DOUBLE(stats.mean, 3.0);
    CHECK_DOUBLE(stats.min, 1.0);
    CHECK_DOUBLE(stats.max, 5.0);

    CHECK_DOUBLE(
        hantek_statistics_variance(&stats), 2.0);

    CHECK_DOUBLE(
        hantek_statistics_stddev(&stats),
        sqrt(2.0));

    printf("test_known_distribution: PASS\n");
}


static void test_adc_samples(void)
{
    hantek_statistics_t stats;

    hantek_statistics_init(&stats);

    for (unsigned i = 0; i < 20400; i++) {

        double value =
            (i % 2 == 0) ? 125.0 : 131.0;

        CHECK(hantek_statistics_add(
            &stats, value) == HANTEK_OK);
    }

    CHECK(stats.count == 20400);

    CHECK_DOUBLE(stats.mean, 128.0);
    CHECK_DOUBLE(stats.min, 125.0);
    CHECK_DOUBLE(stats.max, 131.0);

    CHECK_DOUBLE(
        hantek_statistics_stddev(&stats), 3.0);

    printf("test_adc_samples: PASS\n");
}


static void test_frame_means(void)
{
    hantek_statistics_t stats;

    const double means[] = {
        90.8, 90.9, 91.0, 91.1, 91.2
    };

    hantek_statistics_init(&stats);

    for (unsigned i = 0; i < 5; i++) {

        CHECK(hantek_statistics_add(
            &stats, means[i]) == HANTEK_OK);
    }

    CHECK(stats.count == 5);

    CHECK_DOUBLE(stats.mean, 91.0);
    CHECK_DOUBLE(stats.min, 90.8);
    CHECK_DOUBLE(stats.max, 91.2);

    CHECK_DOUBLE(
        hantek_statistics_variance(&stats),
        0.02);

    CHECK_DOUBLE(
        hantek_statistics_stddev(&stats),
        sqrt(0.02));

    printf("test_frame_means: PASS\n");
}


static void test_numerical_stability(void)
{
    hantek_statistics_t stats;

    hantek_statistics_init(&stats);

    CHECK(hantek_statistics_add(
        &stats, 1000000001.0) == HANTEK_OK);

    CHECK(hantek_statistics_add(
        &stats, 999999999.0) == HANTEK_OK);

    CHECK_DOUBLE(stats.mean, 1000000000.0);

    CHECK_DOUBLE(
        hantek_statistics_variance(&stats),
        1.0);

    printf("test_numerical_stability: PASS\n");
}


static void test_invalid_parameters(void)
{
    hantek_statistics_t stats;

    hantek_statistics_init(&stats);

    CHECK(hantek_statistics_add(
        NULL, 1.0)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_statistics_add(
        &stats, NAN)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_statistics_add(
        &stats, INFINITY)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_statistics_add(
        &stats, -INFINITY)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(stats.count == 0);

    CHECK(isnan(
        hantek_statistics_variance(NULL)));

    CHECK(isnan(
        hantek_statistics_stddev(NULL)));

    printf("test_invalid_parameters: PASS\n");
}


static void test_reset(void)
{
    hantek_statistics_t stats;

    hantek_statistics_init(&stats);

    CHECK(hantek_statistics_add(
        &stats, 100.0) == HANTEK_OK);

    hantek_statistics_init(&stats);

    CHECK(stats.count == 0);

    CHECK(hantek_statistics_add(
        &stats, 50.0) == HANTEK_OK);

    CHECK(stats.count == 1);

    CHECK_DOUBLE(stats.mean, 50.0);
    CHECK_DOUBLE(stats.min, 50.0);
    CHECK_DOUBLE(stats.max, 50.0);

    printf("test_reset: PASS\n");
}


int main(void)
{
    test_init();
    test_single_sample();
    test_constant_samples();
    test_known_distribution();
    test_adc_samples();
    test_frame_means();
    test_numerical_stability();
    test_invalid_parameters();
    test_reset();

    printf("\nAll statistics tests passed\n");

    printf("Statistics structure size: %zu bytes\n",
        sizeof(hantek_statistics_t));

    return EXIT_SUCCESS;
}
