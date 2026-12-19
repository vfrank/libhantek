#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#include <math.h>

#include "hantek.h"
#include "hantek_error.h"
#include "statistics.h"


#define CAPTURE_TIMEOUT_MS 2000
#define MEASUREMENT_REPEATS 5
#define SETTLING_CAPTURES 1
#define VALIDATION_TIMEBASE 15


static uint8_t waveform[HANTEK_MAX_FRAME_BYTES];

static hantek_zero_report_t report;


static const char *vdiv_names[HANTEK_VDIV_COUNT] = {
    "2mV",
    "5mV",
    "10mV",
    "20mV",
    "50mV",
    "100mV",
    "200mV",
    "500mV",
    "1V",
    "2V",
    "5V",
    "10V"
};


static const double vdiv_volts[HANTEK_VDIV_COUNT] = {
    0.002,
    0.005,
    0.010,
    0.020,
    0.050,
    0.100,
    0.200,
    0.500,
    1.000,
    2.000,
    5.000,
    10.000
};


typedef struct {
    hantek_statistics_t raw;
    hantek_statistics_t voltage;
    hantek_statistics_t frame_means;

    double zero_code;
    double volts_per_count;

    bool saturated;

} channel_result_t;


static double monotonic_seconds(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        perror("clock_gettime");
        exit(EXIT_FAILURE);
    }

    return (double)ts.tv_sec +
           (double)ts.tv_nsec * 1e-9;
}

static int measure_range(
    hantek_device_t *device,
    uint8_t channel_mask,
    channel_result_t results[HANTEK_MAX_CHANNELS])
{
    hantek_frame_t frame;

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        results[ch] = (channel_result_t){0};
    }

    /*
     * Discard settling frames.
     */

    for (unsigned f = 0;
         f < SETTLING_CAPTURES; f++) {

        int rc = hantek_capture(
            device,
            waveform,
            sizeof(waveform),
            CAPTURE_TIMEOUT_MS,
            &frame);

        if (rc != HANTEK_OK)
            return rc;
    }

    /*
     * Acquire independent measurement frames.
     */

    for (unsigned f = 0;
         f < MEASUREMENT_REPEATS; f++) {

        int rc = hantek_capture(
            device,
            waveform,
            sizeof(waveform),
            CAPTURE_TIMEOUT_MS,
            &frame);

        if (rc != HANTEK_OK)
            return rc;

        if (frame.channel_mask != channel_mask ||
            frame.sample_count == 0)
            return HANTEK_ERR_PROTOCOL;

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS; ch++) {

            if (!(channel_mask & (1u << ch)))
                continue;

            channel_result_t *r = &results[ch];

            if (f == 0) {

                r->zero_code =
                    frame.scaling[ch].zero_code;

                r->volts_per_count =
                    frame.scaling[ch].volts_per_count;

            } else {

                if (r->zero_code !=
                    frame.scaling[ch].zero_code ||

                    r->volts_per_count !=
                    frame.scaling[ch].volts_per_count)

                    return HANTEK_ERR_INVALID_STATE;
            }

            hantek_statistics_t current_frame;

            hantek_statistics_init(&current_frame);

            for (uint32_t i = 0;
                 i < frame.sample_count; i++) {

                uint8_t raw;
                double voltage;

                rc = hantek_frame_get_sample(
                    &frame, ch, i, &raw);

                if (rc != HANTEK_OK)
                    return rc;

                rc = hantek_frame_get_voltage(
                    &frame, ch, i, &voltage);

                if (rc != HANTEK_OK)
                    return rc;

                if (raw == 0 || raw == 255)
                    r->saturated = true;

                rc = hantek_statistics_add(
                    &r->raw, raw);

                if (rc != HANTEK_OK)
                    return rc;

                rc = hantek_statistics_add(
                    &r->voltage, voltage);

                if (rc != HANTEK_OK)
                    return rc;

                rc = hantek_statistics_add(
                    &current_frame, raw);

                if (rc != HANTEK_OK)
                    return rc;
            }

            rc = hantek_statistics_add(
                &r->frame_means,
                current_frame.mean);

            if (rc != HANTEK_OK)
                return rc;
        }
    }

    return HANTEK_OK;
}

static int run_sweep(
    hantek_device_t *device,
    const char *stage,
    uint8_t channel_mask)
{
    hantek_config_t cfg;

    int rc = hantek_config_default(&cfg);

    if (rc != HANTEK_OK)
        return rc;

    cfg.timebase = VALIDATION_TIMEBASE;

    cfg.trigger.source = 0;
    cfg.trigger.level = 128;
    cfg.trigger.sweep = HANTEK_TRIGGER_AUTO;

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        cfg.channels[ch].enabled =
            (channel_mask & (1u << ch)) != 0;

        cfg.channels[ch].position = 128;

        cfg.channels[ch].coupling =
            HANTEK_COUPLING_DC;

        cfg.channels[ch].bandwidth_limit = false;
    }

    fprintf(stderr,
        "\nSweep %s, channel mask 0x%02X\n",
        stage,
        (unsigned)channel_mask);

    double start = monotonic_seconds();

    for (unsigned v = 0;
         v < HANTEK_VDIV_COUNT; v++) {

        fprintf(stderr,
            "  %s/div\n", vdiv_names[v]);

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS; ch++) {

            cfg.channels[ch].vdiv =
                (hantek_vdiv_t)v;
        }

        rc = hantek_configure(device, &cfg);

        if (rc != HANTEK_OK)
            return rc;

        channel_result_t results[HANTEK_MAX_CHANNELS];

        rc = measure_range(
            device,
            channel_mask,
            results);

        if (rc != HANTEK_OK)
            return rc;

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS; ch++) {

            if (!(channel_mask & (1u << ch)))
                continue;

            const channel_result_t *r =
                &results[ch];

            double correction = 0.0;

            rc = hantek_zero_get(
                device, ch, &correction);

            bool correction_valid =
                (rc == HANTEK_OK);

            if (!correction_valid &&
                rc != HANTEK_ERR_INVALID_STATE)
                return rc;

            double residual_counts =
                r->raw.mean - r->zero_code;

            double residual_div =
                r->voltage.mean / vdiv_volts[v];

            printf(
                "%s,%u,%u,%s,%llu,"
                "%.6f,%.6f,%.0f,%.0f,"
                "%.6f,%.6f,%.9f,"
                "%.6f,%.6f,%.6f,%.6f,"
                "%.6f,%u,%u\n",

                stage,
                (unsigned)channel_mask,
                ch + 1,
                vdiv_names[v],

                (unsigned long long)r->raw.count,

                r->raw.mean,

                hantek_statistics_stddev(
                    &r->raw),

                r->raw.min,
                r->raw.max,

                hantek_statistics_stddev(
                    &r->frame_means),

                r->zero_code,
                r->volts_per_count,

                residual_counts,

                r->voltage.mean * 1000.0,

                hantek_statistics_stddev(
                    &r->voltage) * 1000.0,

                residual_div,

                correction,

                (unsigned)correction_valid,
                (unsigned)r->saturated);
        }
    }

    fprintf(stderr,
        "Sweep %s completed in %.3f sec\n",
        stage,
        monotonic_seconds() - start);

    return HANTEK_OK;
}

int main(int argc, char *argv[])
{
    hantek_device_t *device = NULL;

    int rc;
    int exit_code = EXIT_FAILURE;

    if (argc != 2) {

        fprintf(stderr,
            "Usage: %s offset_coefficients.csv\n",
            argv[0]);

        return EXIT_FAILURE;
    }

    rc = hantek_create(&device);

    if (rc != HANTEK_OK)
        goto error;

    rc = hantek_open(device);

    if (rc != HANTEK_OK)
        goto error;

    hantek_device_info_t info;

    rc = hantek_get_info(device, &info);

    if (rc != HANTEK_OK)
        goto error;

    fprintf(stderr,
        "Device: %s\n", info.name);

    fprintf(stderr,
        "Serial: %s\n", info.serial);

    rc = hantek_load_offset_calibration(
        device, argv[1]);

    if (rc != HANTEK_OK)
        goto error;

    fprintf(stderr,
        "\nDisconnect all external signals.\n"
        "Ground all four inputs.\n"
        "Press ENTER to start validation.\n");

    if (getchar() == EOF)
        goto cleanup;

    printf(
        "stage,mask,channel,vdiv,samples,"
        "raw_mean,raw_stddev,min,max,"
        "frame_mean_stddev,zero_code,"
        "volts_per_count,residual_counts,"
        "residual_mv,noise_mv,residual_div,"
        "correction,correction_valid,saturated\n");

    /*
     * Sweep A: four channels before calibration.
     */

    rc = run_sweep(device, "A", 0x0F);

    if (rc != HANTEK_OK)
        goto error;

    /*
     * Sweep B: one channel before calibration.
     */

    rc = run_sweep(device, "B", 0x01);

    if (rc != HANTEK_OK)
        goto error;

    /*
     * Perform quick zero calibration.
     */

    fprintf(stderr,
        "\nStarting quick zero calibration...\n");

    double start = monotonic_seconds();

    rc = hantek_zero_calibrate_all(
        device,
        waveform,
        sizeof(waveform),
        CAPTURE_TIMEOUT_MS,
        &report);

    fprintf(stderr,
        "Calibration time: %.3f sec\n",
        monotonic_seconds() - start);

    fprintf(stderr,
        "Completed ranges: %u\n",
        report.completed_ranges);

    fprintf(stderr,
        "Calibration status: %d\n",
        report.calibration_status);

    fprintf(stderr,
        "Restore status: %d\n",
        report.restore_status);

    fprintf(stderr,
        "Committed: %s\n",
        report.committed ? "yes" : "no");

    if (rc != HANTEK_OK)
        goto error;

    if (!report.committed) {

        rc = HANTEK_ERR_INVALID_STATE;

        goto error;
    }

    /*
     * Sweep C: four channels after calibration.
     */

    rc = run_sweep(device, "C", 0x0F);

    if (rc != HANTEK_OK)
        goto error;

    /*
     * Sweep D: one channel after calibration.
     */

    rc = run_sweep(device, "D", 0x01);

    if (rc != HANTEK_OK)
        goto error;

    fprintf(stderr,
        "\nValidation completed successfully.\n");

    exit_code = EXIT_SUCCESS;

    goto cleanup;

error:

    fprintf(stderr,
        "\nValidation failed: %d\n", rc);

cleanup:

    hantek_destroy(device);

    return exit_code;
}


