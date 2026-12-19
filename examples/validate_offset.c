#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <math.h>

#include "hantek.h"
#include "hantek_error.h"

#define CAPTURE_REPEATS 5
#define CAPTURE_TIMEOUT_MS 2000

static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];

static int measure_offset(
    hantek_device_t *device,
    const char *label)
{
    double sum_raw = 0.0;
    double sum_voltage = 0.0;

    uint64_t count = 0;

    hantek_frame_t frame;
    int rc;

    /* Discard the first acquisition. */

    rc = hantek_capture(
        device,
        buffer,
        sizeof(buffer),
        CAPTURE_TIMEOUT_MS,
        &frame);

    if (rc != HANTEK_OK)
        return rc;

    for (unsigned n = 0; n < CAPTURE_REPEATS; n++) {

        rc = hantek_capture(
            device,
            buffer,
            sizeof(buffer),
            CAPTURE_TIMEOUT_MS,
            &frame);

        if (rc != HANTEK_OK)
            return rc;

        for (uint32_t i = 0; i < frame.sample_count; i++) {

            uint8_t sample;
            double voltage;

            rc = hantek_frame_get_sample(
                &frame, 0, i, &sample);

            if (rc != HANTEK_OK)
                return rc;

            rc = hantek_frame_get_voltage(
                &frame, 0, i, &voltage);

            if (rc != HANTEK_OK)
                return rc;

            sum_raw += sample;
            sum_voltage += voltage;

            count++;
        }
    }

    if (count == 0)
        return HANTEK_ERR_PROTOCOL;

    double mean_raw = sum_raw / count;
    double mean_voltage = sum_voltage / count;

    printf("\n%s\n", label);

    printf("  Samples:         %llu\n",
        (unsigned long long)count);

    printf("  Mean ADC:        %.6f\n",
        mean_raw);

    printf("  Zero code:       %.6f\n",
        frame.scaling[0].zero_code);

    printf("  Volts per count: %.9f\n",
        frame.scaling[0].volts_per_count);

    printf("  Mean voltage:    %+.6f mV\n",
        mean_voltage * 1000.0);

    printf("  Absolute error:  %.6f mV\n",
        fabs(mean_voltage) * 1000.0);

    return HANTEK_OK;
}

int main(int argc, char **argv)
{
    if (argc != 2) {

        fprintf(stderr,
            "Usage: %s offset_coefficients.csv\n",
            argv[0]);

        return EXIT_FAILURE;
    }

    hantek_device_t *device = NULL;
    hantek_config_t cfg;
    hantek_device_info_t info;

    int rc = hantek_create(&device);

    if (rc != HANTEK_OK)
        goto cleanup;

    rc = hantek_open(device);

    if (rc != HANTEK_OK)
        goto cleanup;

    rc = hantek_get_info(device, &info);

    if (rc != HANTEK_OK)
        goto cleanup;

    printf("Device: %s\n", info.name);
    printf("Serial: %s\n", info.serial);

    rc = hantek_config_default(&cfg);

    if (rc != HANTEK_OK)
        goto cleanup;

    cfg.timebase = 15;

    cfg.channels[0].vdiv = HANTEK_VDIV_100MV;
    cfg.channels[0].position = 100;
    cfg.channels[0].coupling = HANTEK_COUPLING_DC;

    cfg.trigger.sweep = HANTEK_TRIGGER_AUTO;

    rc = hantek_configure(device, &cfg);

    if (rc != HANTEK_OK)
        goto cleanup;

    printf("Channel:  CH1\n");
    printf("Range:    100 mV/div\n");
    printf("Position: %u\n",
        (unsigned)cfg.channels[0].position);

    /* Measurement using reference coefficients. */

    rc = measure_offset(
        device,
        "Reference scaling");

    if (rc != HANTEK_OK)
        goto cleanup;

    /* Load experimental coefficients. */

    rc = hantek_load_offset_calibration(
        device,
        argv[1]);

    if (rc != HANTEK_OK)
        goto cleanup;

    /* Measurement using experimental coefficients. */

    rc = measure_offset(
        device,
        "Calibrated scaling");

cleanup:

    if (device != NULL)
        hantek_destroy(device);

    if (rc != HANTEK_OK) {

        fprintf(stderr, "Error: %d\n", rc);

        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
