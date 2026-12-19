#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#include <inttypes.h>

#include "hantek.h"
#include "hantek_error.h"

#define CAPTURE_TIMEOUT_MS 2000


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


static void print_report(
    const hantek_zero_report_t *r)
{
    printf(
        "channel,mode,vdiv,frames,samples,"
        "mean,stddev,min,max,"
        "frame_mean_stddev,static_zero,"
        "correction,saturated,valid\n");

    for (unsigned v = 0;
         v < HANTEK_VDIV_COUNT; v++) {

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS; ch++) {

            const hantek_zero_result_t *result =
                &r->results[ch][v];

            if (result->frame_count == 0)
                continue;

            printf(
                "%u,%u,%s,%u,%llu,"
                "%.6f,%.6f,%.0f,%.0f,"
                "%.6f,%.6f,%.6f,%u,%u\n",

                ch + 1,
                (unsigned)r->mode,
                vdiv_names[v],

                result->frame_count,

                (unsigned long long)
                    result->sample_count,

                result->mean,
                result->stddev,
                result->min,
                result->max,

                result->frame_mean_stddev,

                result->static_zero,
                result->correction,

                (unsigned)result->saturated,
                (unsigned)result->valid);
        }
    }
}


static void print_summary(
    const hantek_zero_report_t *r,
    double elapsed)
{
    unsigned valid_count = 0;
    unsigned saturated_count = 0;

    uint64_t sample_count = 0;

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        for (unsigned v = 0;
             v < HANTEK_VDIV_COUNT; v++) {

            const hantek_zero_result_t *result =
                &r->results[ch][v];

            if (result->valid)
                valid_count++;

            if (result->saturated)
                saturated_count++;

            sample_count += result->sample_count;
        }
    }

    fprintf(stderr, "\nCalibration summary\n");
    fprintf(stderr, "-------------------\n");

    fprintf(stderr,
        "ADC mode:             %u\n",
        (unsigned)r->mode);

    fprintf(stderr,
        "Completed ranges:     %u / %u\n",
        r->completed_ranges,
        HANTEK_VDIV_COUNT);

    fprintf(stderr,
        "Valid coefficients:   %u / %u\n",
        valid_count,
        HANTEK_MAX_CHANNELS * HANTEK_VDIV_COUNT);

    fprintf(stderr,
        "Saturated channels:   %u\n",
        saturated_count);

    fprintf(stderr,
        "Processed samples:    %llu\n",
        (unsigned long long)sample_count);

    fprintf(stderr,
        "Calibration status:   %d\n",
        r->calibration_status);

    fprintf(stderr,
        "Restore status:       %d\n",
        r->restore_status);

    fprintf(stderr,
        "Committed:            %s\n",
        r->committed ? "yes" : "no");

    fprintf(stderr,
        "Execution time:       %.3f sec\n",
        elapsed);
}


static bool configs_equal(
    const hantek_config_t *a,
    const hantek_config_t *b)
{
    if (a->timebase != b->timebase ||
        a->buffer_len != b->buffer_len)
        return false;

    if (a->trigger.source != b->trigger.source ||
        a->trigger.level != b->trigger.level ||
        a->trigger.sweep != b->trigger.sweep ||
        a->trigger.slope != b->trigger.slope ||
        a->trigger.horizontal_position_percent !=
        b->trigger.horizontal_position_percent)
        return false;

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        const hantek_channel_config_t *x =
            &a->channels[ch];

        const hantek_channel_config_t *y =
            &b->channels[ch];

        if (x->enabled != y->enabled ||
            x->vdiv != y->vdiv ||
            x->coupling != y->coupling ||
            x->position != y->position ||
            x->bandwidth_limit != y->bandwidth_limit)
            return false;
    }

    return true;
}


int main(int argc, char *argv[])
{
    hantek_device_t *device = NULL;
    const char *offset_filename = argv[1];
    const char *runtime_filename = argv[2];

    int rc;
    int exit_code = EXIT_FAILURE;


    if (argc != 3) {

       fprintf(stderr,
             "Usage: %s <offset.csv> <runtime_zero.csv>\n",
             argv[0]);

       goto cleanup;
    }

    rc = hantek_create(&device);

    if (rc != HANTEK_OK) {

        fprintf(stderr,
            "hantek_create failed: %d\n", rc);

        goto cleanup;
    }

    rc = hantek_open(device);

    if (rc != HANTEK_OK) {

        fprintf(stderr,
            "hantek_open failed: %d\n", rc);

        goto cleanup;
    }

    hantek_device_info_t info;

    rc = hantek_get_info(device, &info);

    if (rc != HANTEK_OK) {

        fprintf(stderr,
            "hantek_get_info failed: %d\n", rc);

        goto cleanup;
    }

    fprintf(stderr,
        "Device: %s\n", info.name);

    fprintf(stderr,
        "Serial: %s\n", info.serial);

    rc = hantek_load_offset_calibration(
          device, offset_filename);

    if (rc != HANTEK_OK) {

        fprintf(stderr,
            "Loading offset calibration failed: %d\n",
            rc);

        goto cleanup;
    }

    hantek_config_t original;

    rc = hantek_config_default(&original);

    if (rc != HANTEK_OK)
        goto cleanup;

    /*
     * Deliberately use a configuration different
     * from the quick calibration configuration.
     */

    original.timebase = 18;

    original.channels[0].enabled = true;
    original.channels[0].vdiv = HANTEK_VDIV_100MV;
    original.channels[0].position = 128;

    original.channels[1].enabled = false;
    original.channels[2].enabled = false;
    original.channels[3].enabled = false;

    original.trigger.source = 0;
    original.trigger.level = 140;

    original.trigger.horizontal_position_percent =
        35.0;

    rc = hantek_configure(device, &original);

    if (rc != HANTEK_OK) {

        fprintf(stderr,
            "Initial configuration failed: %d\n",
            rc);

        goto cleanup;
    }

    fprintf(stderr,
        "\nDisconnect all external signals.\n"
        "Ground all four oscilloscope inputs.\n"
        "Press ENTER to start calibration.\n");

    if (getchar() == EOF) {

        fprintf(stderr, "Calibration cancelled.\n");

        goto cleanup;
    }

    fprintf(stderr, "Calibrating...\n");

    double start = monotonic_seconds();

    rc = hantek_zero_calibrate_all(
        device,
        waveform,
        sizeof(waveform),
        CAPTURE_TIMEOUT_MS,
        &report);

    double elapsed =
        monotonic_seconds() - start;

    print_report(&report);

    print_summary(&report, elapsed);

    if (rc != HANTEK_OK) {

        fprintf(stderr,
            "Quick calibration failed: %d\n", rc);

        goto cleanup;
    }

    hantek_config_t restored;

    rc = hantek_get_config(device, &restored);

    if (rc != HANTEK_OK) {

        fprintf(stderr,
            "Reading restored configuration failed: %d\n",
            rc);

        goto cleanup;
    }

    if (!configs_equal(&original, &restored)) {

        fprintf(stderr,
            "Configuration restoration: FAIL\n");

        goto cleanup;
    }

    fprintf(stderr,
        "Configuration restoration: PASS\n");

    double correction;

    rc = hantek_zero_get(
        device, 0, &correction);

    if (rc != HANTEK_OK) {

        fprintf(stderr,
            "Reading active correction failed: %d\n",
            rc);

        goto cleanup;
    }

    fprintf(stderr,
        "Active CH1 correction: %.6f counts\n",
        correction);

    exit_code = EXIT_SUCCESS;

    /*
     * Obtain the calibration timestamp.
     */

    int64_t timestamp;

    rc = hantek_zero_get_timestamp(
          device,
          &timestamp);

    if (rc != HANTEK_OK) {

       fprintf(stderr,
             "Cannot obtain calibration timestamp: %d\n",
             rc);

       hantek_destroy(device);

       goto cleanup;
    }

    /*
     * Save runtime calibration.
     */

    rc = hantek_zero_save(
          device,
          runtime_filename);

    if (rc != HANTEK_OK) {

       fprintf(stderr,
             "Cannot save runtime calibration: %d\n",
             rc);

       hantek_destroy(device);

       goto cleanup;
    }

    fprintf(stderr,
          "Calibration timestamp: %" PRId64 "\n",
          timestamp);

    fprintf(stderr,
          "Runtime calibration saved: %s\n",
          runtime_filename);

cleanup:

    hantek_destroy(device);

    return exit_code;
}
