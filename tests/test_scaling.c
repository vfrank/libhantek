#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#include "scaling.h"
#include "hantek_error.h"


#define CHECK(expr)                                      \
    do {                                                 \
        if (!(expr)) {                                   \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", \
                    __FILE__, __LINE__, #expr);           \
            exit(EXIT_FAILURE);                          \
        }                                                \
    } while (0)


#define CHECK_NEAR(a, b) \
    CHECK(fabs((a) - (b)) < 1e-9)


static void test_counts_per_div(void)
{
    CHECK_NEAR(hantek_scaling_counts_per_div(1), 21.1);
    CHECK_NEAR(hantek_scaling_counts_per_div(2), 21.6);
    CHECK_NEAR(hantek_scaling_counts_per_div(4), 24.15);

    CHECK(isnan(hantek_scaling_counts_per_div(0)));
    CHECK(isnan(hantek_scaling_counts_per_div(3)));
    CHECK(isnan(hantek_scaling_counts_per_div(255)));

    printf("test_counts_per_div: PASS\n");
}


static void test_zero_code(void)
{
    static const struct {
        uint8_t mode;
        double normal_lo;
        double normal_hi;
        double narrow_lo;
        double narrow_hi;
    } cases[] = {
        {1, 43.0, 212.0, 99.0, 156.0},
        {2, 39.0, 216.0, 92.0, 162.0},
        {4, 31.0, 224.0, 89.0, 166.0}
    };

    for (unsigned i = 0;
         i < sizeof(cases) / sizeof(cases[0]);
         i++) {

        for (int v = HANTEK_VDIV_2MV;
             v <= HANTEK_VDIV_10V;
             v++) {

            bool narrow =
                v == HANTEK_VDIV_50MV ||
                v == HANTEK_VDIV_500MV ||
                v == HANTEK_VDIV_5V;

            double lo = narrow ?
                cases[i].narrow_lo :
                cases[i].normal_lo;

            double hi = narrow ?
                cases[i].narrow_hi :
                cases[i].normal_hi;

            for (unsigned p = 0; p < 256; p++) {

                double expected =
                    lo + p * (hi - lo) / 255.0;

                double actual =
                    hantek_scaling_zero_code(
                        (uint8_t)p,
                        (hantek_vdiv_t)v,
                        cases[i].mode);

                CHECK_NEAR(actual, expected);
            }
        }
    }

    printf("test_zero_code: PASS\n");
}


static void test_scaling_init(void)
{
    static const double expected_vdiv[] = {
        0.002, 0.005, 0.010, 0.020,
        0.050, 0.100, 0.200, 0.500,
        1.000, 2.000, 5.000, 10.000
    };

    static const uint8_t modes[] = {1, 2, 4};

    static const double expected_counts[] = {
        21.1, 21.6, 24.15
    };

    hantek_scaling_t scaling;

    hantek_channel_config_t config = {
        .position = 128
    };

    for (unsigned m = 0; m < 3; m++) {

        for (unsigned v = 0; v < 12; v++) {

            config.vdiv = (hantek_vdiv_t)v;

            CHECK(hantek_scaling_init(
                &scaling, &config, modes[m])
                == HANTEK_OK);

            CHECK_NEAR(
                scaling.volts_per_count,
                expected_vdiv[v] /
                expected_counts[m]);

            CHECK_NEAR(
                scaling.zero_code,
                hantek_scaling_zero_code(
                    128, config.vdiv, modes[m]));
        }
    }

    printf("test_scaling_init: PASS\n");
}


static void test_adc_to_voltage(void)
{
    hantek_scaling_t scaling = {
        .zero_code = 128.0,
        .volts_per_count = 0.004
    };

    CHECK_NEAR(
        hantek_scaling_adc_to_voltage(&scaling, 128),
        0.0);

    CHECK_NEAR(
        hantek_scaling_adc_to_voltage(&scaling, 178),
        0.2);

    CHECK_NEAR(
        hantek_scaling_adc_to_voltage(&scaling, 78),
        -0.2);

    CHECK_NEAR(
        hantek_scaling_adc_to_voltage(&scaling, 0),
        -0.512);

    CHECK_NEAR(
        hantek_scaling_adc_to_voltage(&scaling, 255),
        0.508);

    printf("test_adc_to_voltage: PASS\n");
}


static void test_invalid_parameters(void)
{
    hantek_scaling_t scaling;

    hantek_channel_config_t config = {
        .vdiv = HANTEK_VDIV_100MV,
        .position = 128
    };

    CHECK(hantek_scaling_init(NULL, &config, 4)
          == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_scaling_init(&scaling, NULL, 4)
          == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_scaling_init(&scaling, &config, 3)
          == HANTEK_ERR_INVALID_PARAMETER);

    config.vdiv = (hantek_vdiv_t)255;

    CHECK(hantek_scaling_init(&scaling, &config, 4)
          == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(isnan(hantek_scaling_zero_code(
        128, config.vdiv, 4)));

    CHECK(isnan(hantek_scaling_zero_code(
        128, HANTEK_VDIV_100MV, 3)));

    printf("test_invalid_parameters: PASS\n");
}

static void test_calibrated_scaling(void)
{
    hantek_channel_config_t config = {
        .enabled = true,
        .vdiv = HANTEK_VDIV_100MV,
        .coupling = HANTEK_COUPLING_DC,
        .position = 128
    };

    hantek_scaling_t reference;
    hantek_scaling_t scaling;

    hantek_vertical_calibration_t calibration = {
        .zero_intercept = 28.0,
        .zero_slope = 0.78,
        .volts_per_count = 0.005,

        .position_min = 64,
        .position_max = 192,

        .offset_valid = true,
        .gain_valid = true
    };

    CHECK(hantek_scaling_init(
        &reference, &config, 4
    ) == HANTEK_OK);

    /* No experimental calibration. */

    CHECK(hantek_scaling_init_calibrated(
        &scaling, &config, 4, NULL
    ) == HANTEK_OK);

    CHECK(scaling.zero_code == reference.zero_code);

    CHECK(scaling.volts_per_count ==
          reference.volts_per_count);

    /* Both coefficients calibrated. */

    CHECK(hantek_scaling_init_calibrated(
        &scaling, &config, 4, &calibration
    ) == HANTEK_OK);

    CHECK(fabs(scaling.zero_code - 127.84) < 1e-9);

    CHECK(scaling.volts_per_count == 0.005);

    /* Offset calibration only. */

    calibration.gain_valid = false;

    CHECK(hantek_scaling_init_calibrated(
        &scaling, &config, 4, &calibration
    ) == HANTEK_OK);

    CHECK(fabs(scaling.zero_code - 127.84) < 1e-9);

    CHECK(scaling.volts_per_count ==
          reference.volts_per_count);

    /* Gain calibration only. */

    calibration.offset_valid = false;
    calibration.gain_valid = true;

    CHECK(hantek_scaling_init_calibrated(
        &scaling, &config, 4, &calibration
    ) == HANTEK_OK);

    CHECK(scaling.zero_code == reference.zero_code);

    CHECK(scaling.volts_per_count == 0.005);

    /* Position outside calibrated interval. */

    calibration.offset_valid = true;
    config.position = 255;

    CHECK(hantek_scaling_init(
        &reference, &config, 4
    ) == HANTEK_OK);

    CHECK(hantek_scaling_init_calibrated(
        &scaling, &config, 4, &calibration
    ) == HANTEK_OK);

    CHECK(scaling.zero_code == reference.zero_code);

    CHECK(scaling.volts_per_count == 0.005);
}
int main(void)
{
    test_counts_per_div();
    test_zero_code();
    test_scaling_init();
    test_adc_to_voltage();
    test_invalid_parameters();
    test_calibrated_scaling();

    printf("All scaling tests passed\n");

    return EXIT_SUCCESS;
}
