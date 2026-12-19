#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>

#include "hantek.h"

#define CAPTURE_REPEATS 5
#define TIMEOUT_MS 2000
#define CHANNEL 0

static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];

#define CHECK_OK(expr)                          \
    do {                                        \
        int rc_ = (expr);                       \
        if (rc_ != HANTEK_OK) {                  \
            fprintf(stderr,                     \
                "%s failed: %d\n", #expr, rc_);  \
            goto cleanup;                       \
        }                                       \
    } while (0)


static int measure(
    hantek_device_t *device,
    const char *label)
{
    hantek_frame_t frame;

    double sum = 0.0;
    double sum_sq = 0.0;

    uint64_t raw_sum = 0;
    uint64_t count = 0;

    for (unsigned repeat = 0;
         repeat < CAPTURE_REPEATS;
         repeat++) {

        int rc = hantek_capture(
            device,
            buffer,
            sizeof(buffer),
            TIMEOUT_MS,
            &frame);

        if (rc != HANTEK_OK)
            return rc;

        for (uint32_t i = 0;
             i < frame.sample_count;
             i++) {

            uint8_t sample;
            double voltage;

            rc = hantek_frame_get_sample(
                &frame, CHANNEL, i, &sample);

            if (rc != HANTEK_OK)
                return rc;

            rc = hantek_frame_get_voltage(
                &frame, CHANNEL, i, &voltage);

            if (rc != HANTEK_OK)
                return rc;

            raw_sum += sample;
            sum += voltage;
            sum_sq += voltage * voltage;
            count++;
        }
    }

    if (count == 0)
        return HANTEK_ERR_BAD_CALIBRATION;

    double mean = sum / (double)count;

    double variance =
        sum_sq / (double)count - mean * mean;

    double stddev = sqrt(fmax(variance, 0.0));

    double correction;

    int rc = hantek_zero_get(
        device, CHANNEL, &correction);

    printf("\n%s\n", label);
    printf("-----------------------------\n");

    printf("Samples:        %llu\n",
        (unsigned long long)count);

    printf("Mean ADC:       %.6f\n",
        (double)raw_sum / (double)count);

    printf("Zero code:      %.6f\n",
        frame.scaling[CHANNEL].zero_code);

    printf("Mean voltage:   %+.6f mV\n",
        mean * 1000.0);

    printf("Stddev:         %.6f mV\n",
        stddev * 1000.0);

    if (rc == HANTEK_OK) {

        printf("Correction:     %+.6f counts\n",
            correction);

    } else if (rc == HANTEK_ERR_INVALID_STATE) {

        printf("Correction:     not set\n");

    } else {

        return rc;
    }

    return HANTEK_OK;
}


int main(int argc, char **argv)
{
    hantek_device_t *device = NULL;

    hantek_config_t config;

    double correction;

    int result = EXIT_FAILURE;

    if (argc != 2) {

        fprintf(stderr,
            "Usage: %s offset_coefficients.csv\n",
            argv[0]);

        return EXIT_FAILURE;
    }

    CHECK_OK(hantek_create(&device));
    CHECK_OK(hantek_open(device));

    CHECK_OK(hantek_load_offset_calibration(
        device, argv[1]));

    CHECK_OK(hantek_config_default(&config));

    config.channels[CHANNEL].vdiv =
        HANTEK_VDIV_2MV;

    config.channels[CHANNEL].position = 128;

    config.channels[CHANNEL].coupling =
        HANTEK_COUPLING_DC;

    config.timebase = 15;

    config.trigger.sweep = HANTEK_TRIGGER_AUTO;

    CHECK_OK(hantek_configure(device, &config));

    printf("Ground CH1 and press Enter...\n");

    if (getchar() == EOF)
        goto cleanup;

    /* Initial measurement */

    CHECK_OK(measure(
        device, "1. Before zero calibration"));

    /* First calibration */

    CHECK_OK(hantek_zero_calibrate(
        device,
        CHANNEL,
        buffer,
        sizeof(buffer),
        TIMEOUT_MS));

    CHECK_OK(measure(
        device, "2. After first calibration"));

    /* Repeated calibration */

    CHECK_OK(hantek_zero_calibrate(
        device,
        CHANNEL,
        buffer,
        sizeof(buffer),
        TIMEOUT_MS));

    CHECK_OK(measure(
        device, "3. After second calibration"));

    /* Clear correction */

    CHECK_OK(hantek_zero_clear(
        device, CHANNEL));

    CHECK_OK(measure(
        device, "4. After clearing correction"));

    /* Restore correction */

    CHECK_OK(hantek_zero_calibrate(
        device,
        CHANNEL,
        buffer,
        sizeof(buffer),
        TIMEOUT_MS));

    CHECK_OK(measure(
        device, "5. After restoring correction"));

    /* Reconfigure */

    CHECK_OK(hantek_configure(device, &config));

    if (hantek_zero_get(
            device, CHANNEL, &correction)
            != HANTEK_ERR_INVALID_STATE) {

        fprintf(stderr,
            "Correction invalidation failed\n");

        goto cleanup;
    }

    CHECK_OK(measure(
        device, "6. After reconfiguration"));

    printf("\nValidation sequence completed.\n");

    result = EXIT_SUCCESS;

cleanup:

    hantek_destroy(device);

    return result;
}
