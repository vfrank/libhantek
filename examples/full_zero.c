#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <inttypes.h>
#include <time.h>
#include <math.h>
#include <string.h>
#include <sys/stat.h>

#include "hantek.h"
#include "hantek_error.h"

#define CAPTURE_TIMEOUT_MS 2000u
#define FULL_CONFIGURATIONS 184u
#define BW_COUNT 2u
#define FULL_COEFFICIENTS (HANTEK_MAX_CHANNELS * HANTEK_VDIV_COUNT * \
                           HANTEK_ADC_MODE_COUNT * BW_COUNT)

static uint8_t waveform[HANTEK_MAX_FRAME_BYTES];
static hantek_zero_full_report_t report;

static double reference_zero[HANTEK_MAX_CHANNELS]
                            [HANTEK_VDIV_COUNT]
                            [HANTEK_ADC_MODE_COUNT]
                            [BW_COUNT];

static const char *const vdiv_names[HANTEK_VDIV_COUNT] = {
    "2mV", "5mV", "10mV", "20mV", "50mV", "100mV",
    "200mV", "500mV", "1V", "2V", "5V", "10V"
};

static const uint8_t modes[] = {1, 2, 4};
static const uint8_t timebases[] = {3, 7, 15};

static double monotonic_seconds(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return -1.0;

    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}


/* Prepare a configuration for scaling queries only: no USB writes. */
static hantek_config_t key_config(
    const hantek_config_t *original,
    unsigned ch, unsigned v, unsigned m, unsigned bw)
{
    hantek_config_t cfg = *original;

    cfg.timebase = timebases[m];
    cfg.trigger.source = (uint8_t)ch;

    for (unsigned i = 0; i < HANTEK_MAX_CHANNELS; i++) {

        cfg.channels[i].enabled = (i == ch);
        cfg.channels[i].vdiv = (hantek_vdiv_t)v;
        cfg.channels[i].position = 128;
        cfg.channels[i].coupling = HANTEK_COUPLING_DC;
        cfg.channels[i].bandwidth_limit = bw != 0;
    }

    return cfg;
}


/*
 * The new context has no runtime corrections. Record its static
 * zero codes so we can verify effective scaling after reloading.
 */
static int collect_reference(
    const hantek_device_t *device,
    const hantek_config_t *original)
{
    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++)
        for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++)
            for (unsigned m = 0; m < HANTEK_ADC_MODE_COUNT; m++)
                for (unsigned bw = 0; bw < BW_COUNT; bw++) {

                    hantek_config_t cfg =
                        key_config(original, ch, v, m, bw);

                    hantek_scaling_t scaling;

                    int rc = hantek_get_scaling(
                        device, &cfg, ch, &scaling);

                    if (rc != HANTEK_OK)
                        return rc;

                    reference_zero[ch][v][m][bw] = scaling.zero_code;
                }

    return HANTEK_OK;
}


static void print_report(const hantek_zero_full_report_t *r)
{
    puts("channel,mode,vdiv,bw_limit,measurements,samples,"
         "correction,min_correction,max_correction,mask_spread,"
         "saturated,valid");

    for (unsigned m = 0; m < HANTEK_ADC_MODE_COUNT; m++)
        for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++)
            for (unsigned bw = 0; bw < BW_COUNT; bw++)
                for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {

                    const hantek_zero_full_result_t *x =
                        &r->results[ch][v][m][bw];

                    if (x->measurements == 0 && x->sample_count == 0 &&
                        !x->saturated)
                        continue;

                    printf("%u,%u,%s,%u,%u,%" PRIu64 ","
                           "%.9f,%.9f,%.9f,%.9f,%u,%u\n",
                           ch + 1u,
                           (unsigned)modes[m],
                           vdiv_names[v], bw,
                           x->measurements, x->sample_count,
                           x->correction,
                           x->min_correction, x->max_correction,
                           x->max_correction - x->min_correction,
                           (unsigned)x->saturated, (unsigned)x->valid);
                }
}


static void print_summary(
    const hantek_zero_full_report_t *r,
    double elapsed)
{
    double minimum = INFINITY;
    double maximum = -INFINITY;
    double max_spread = 0.0;

    unsigned spread_ch = 0, spread_v = 0, spread_m = 0, spread_bw = 0;

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++)
        for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++)
            for (unsigned m = 0; m < HANTEK_ADC_MODE_COUNT; m++)
                for (unsigned bw = 0; bw < BW_COUNT; bw++) {

                    const hantek_zero_full_result_t *x =
                        &r->results[ch][v][m][bw];

                    if (!x->valid)
                        continue;

                    if (x->correction < minimum)
                        minimum = x->correction;

                    if (x->correction > maximum)
                        maximum = x->correction;

                    double spread = x->max_correction - x->min_correction;

                    if (spread > max_spread) {

                        max_spread = spread;
                        spread_ch = ch;
                        spread_v = v;
                        spread_m = m;
                        spread_bw = bw;
                    }
                }

    fprintf(stderr, "\nFull calibration summary\n"
                    "------------------------\n"
                    "Completed configurations: %u / %u\n"
                    "Valid coefficients:       %u / %u\n"
                    "Saturated coefficients:   %u\n"
                    "Processed samples:        %" PRIu64 "\n",
            r->completed_configurations, FULL_CONFIGURATIONS,
            r->valid_coefficients, FULL_COEFFICIENTS,
            r->saturated_coefficients, r->processed_samples);

    if (r->valid_coefficients != 0) {
        fprintf(stderr, "Minimum correction:       %+.6f counts\n"
                        "Maximum correction:       %+.6f counts\n"
                        "Maximum mask variation:   %.6f counts\n",
                minimum, maximum, max_spread);

        if (max_spread > 0.0)
            fprintf(stderr, "  CH%u %s mode=%u BW=%s\n",
                    spread_ch + 1u, vdiv_names[spread_v],
                    (unsigned)modes[spread_m], spread_bw ? "ON" : "OFF");
    }

    fprintf(stderr, "Calibration status:       %d\n",
            r->calibration_status);

    if (r->restore_attempted)
        fprintf(stderr, "Restore status:           %d\n", r->restore_status);
    else
        fprintf(stderr, "Restore status:           not attempted (%d)\n",
                r->restore_status);

    fprintf(stderr, "Committed:                %s\n",
            r->committed ? "yes" : "no");

    if (elapsed >= 0.0)
        fprintf(stderr, "Execution time:           %.3f sec\n", elapsed);
}


/* Compare semantic fields rather than struct padding. */
static bool configs_equal(
    const hantek_config_t *a, const hantek_config_t *b)
{
    if (a->timebase != b->timebase || a->buffer_len != b->buffer_len ||
        a->trigger.source != b->trigger.source ||
        a->trigger.level != b->trigger.level ||
        a->trigger.sweep != b->trigger.sweep ||
        a->trigger.slope != b->trigger.slope ||
        a->trigger.horizontal_position_percent !=
            b->trigger.horizontal_position_percent)
        return false;

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {

        const hantek_channel_config_t *x = &a->channels[ch];
        const hantek_channel_config_t *y = &b->channels[ch];

        if (x->enabled != y->enabled || x->vdiv != y->vdiv ||
            x->coupling != y->coupling || x->position != y->position ||
            x->bandwidth_limit != y->bandwidth_limit)
            return false;
    }

    return true;
}


/*
 * Version 3 has five header lines. After successful library loading
 * (which rejects duplicates and invalid keys), the saved file must
 * contain exactly FULL_COEFFICIENTS records.
 */
static bool complete_csv(const char *filename)
{
    FILE *file = fopen(filename, "r");

    if (!file)
        return false;

    char line[256];
    unsigned lines = 0;
    bool ok = true;

    while (fgets(line, sizeof(line), file)) {

        if (!strchr(line, '\n') || ++lines > 5u + FULL_COEFFICIENTS) {

            ok = false;
            break;
        }
    }

    if (ferror(file) || lines != 5u + FULL_COEFFICIENTS)
        ok = false;

    if (fclose(file) != 0)
        ok = false;

    return ok;
}


/* Reload and verify 288 effective zero codes without reconfiguration. */
static int verify_saved(
    hantek_device_t *device,
    const hantek_config_t *original,
    const char *filename,
    int64_t timestamp)
{
    int rc = hantek_zero_load(device, filename);

    if (rc != HANTEK_OK)
        return rc;

    int64_t loaded_timestamp;

    rc = hantek_zero_get_timestamp(device, &loaded_timestamp);

    if (rc != HANTEK_OK)
        return rc;

    if (loaded_timestamp != timestamp || !complete_csv(filename))
        return HANTEK_ERR_BAD_CALIBRATION;

    double max_error = 0.0;
    unsigned verified = 0;

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++)
        for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++)
            for (unsigned m = 0; m < HANTEK_ADC_MODE_COUNT; m++)
                for (unsigned bw = 0; bw < BW_COUNT; bw++) {

                    hantek_config_t cfg =
                        key_config(original, ch, v, m, bw);

                    hantek_scaling_t scaling;

                    rc = hantek_get_scaling(device, &cfg, ch, &scaling);

                    if (rc != HANTEK_OK)
                        return rc;

                    double expected = reference_zero[ch][v][m][bw] +
                        report.results[ch][v][m][bw].correction;

                    double error = fabs(scaling.zero_code - expected);

                    if (!isfinite(error) || error > 1e-9) {

                        fprintf(stderr,
                                "Persistence mismatch: CH%u %s mode=%u BW=%u\n",
                                ch + 1u, vdiv_names[v], (unsigned)modes[m], bw);
                        return HANTEK_ERR_BAD_CALIBRATION;
                    }

                    if (error > max_error)
                        max_error = error;

                    verified++;
                }

    fprintf(stderr, "Reloaded coefficients:    %u / %u\n"
                    "Maximum reload error:     %.9g counts\n",
            verified, FULL_COEFFICIENTS, max_error);

    return HANTEK_OK;
}


static bool same_file(const char *a, const char *b)
{
    if (strcmp(a, b) == 0)
        return true;

    struct stat x, y;

    return stat(a, &x) == 0 && stat(b, &y) == 0 &&
        x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}


int main(int argc, char **argv)
{
    if (argc != 2 && argc != 3) {

        fprintf(stderr, "Usage: %s [offset.csv] runtime_zero.csv\n", argv[0]);
        return EXIT_FAILURE;
    }

    const char *offset_filename = argc == 3 ? argv[1] : NULL;
    const char *runtime_filename = argv[argc - 1];

    if (!*runtime_filename ||
        (offset_filename && (!*offset_filename ||
                            same_file(offset_filename, runtime_filename)))) {

        fprintf(stderr, "Static and runtime calibration must use distinct files.\n");
        return EXIT_FAILURE;
    }

    hantek_device_t *device = NULL;
    int exit_code = EXIT_FAILURE;
    const char *operation = "hantek_create";
    int rc = hantek_create(&device);

    if (rc != HANTEK_OK)
        goto failure;

    operation = "hantek_open";
    rc = hantek_open(device);

    if (rc != HANTEK_OK)
        goto failure;

    hantek_device_info_t info;

    operation = "hantek_get_info";
    rc = hantek_get_info(device, &info);

    if (rc != HANTEK_OK)
        goto failure;

    fprintf(stderr, "Device: %s\nSerial: %s\n", info.name, info.serial);

    if (offset_filename) {

        operation = "Loading static offset calibration";
        rc = hantek_load_offset_calibration(device, offset_filename);

        if (rc != HANTEK_OK)
            goto failure;

        fprintf(stderr, "Static calibration: %s\n", offset_filename);

    } else {

        fprintf(stderr, "Using reference scaling coefficients.\n");
    }

    hantek_config_t original;

    operation = "hantek_config_default";
    rc = hantek_config_default(&original);

    if (rc != HANTEK_OK)
        goto failure;

    original.timebase = 18;

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++)
        original.channels[ch].enabled = (ch == 0);

    original.channels[0].vdiv = HANTEK_VDIV_100MV;
    original.channels[0].position = 128;
    original.channels[0].coupling = HANTEK_COUPLING_DC;
    original.channels[0].bandwidth_limit = false;
    original.trigger.source = 0;
    original.trigger.level = 140;
    original.trigger.horizontal_position_percent = 35.0;

    operation = "Initial configuration";
    rc = hantek_configure(device, &original);

    if (rc != HANTEK_OK)
        goto failure;

    operation = "Reference scaling";
    rc = collect_reference(device, &original);

    if (rc != HANTEK_OK)
        goto failure;

    fprintf(stderr, "\nWarm up the oscilloscope for 15-20 minutes.\n"
                    "Disconnect all external signals.\n"
                    "Ground all four inputs.\n"
                    "Output calibration: %s\n"
                    "Press ENTER to start full calibration.\n",
            runtime_filename);

    if (getchar() == EOF) {
        fprintf(stderr, "Calibration cancelled.\n");
        goto cleanup;
    }

    fprintf(stderr, "Calibrating (%u configurations; please wait)...\n",
            FULL_CONFIGURATIONS);

    double start = monotonic_seconds();

    operation = "Full zero calibration";
    rc = hantek_zero_calibrate_full(
        device, waveform, sizeof(waveform),
        CAPTURE_TIMEOUT_MS, &report);

    double end = monotonic_seconds();

    print_report(&report);
    print_summary(&report, start < 0.0 || end < 0.0 ? -1.0 : end - start);

    if (rc != HANTEK_OK)
        goto failure;

    if (fflush(stdout) != 0 || ferror(stdout)) {
        operation = "Writing CSV report";
        rc = HANTEK_ERR_FILE_IO;
        goto failure;
    }

    if (!report.committed ||
        report.valid_coefficients != FULL_COEFFICIENTS ||
        report.completed_configurations != FULL_CONFIGURATIONS) {

        operation = "Incomplete full calibration";
        rc = HANTEK_ERR_INCOMPLETE_CALIBRATION;
        goto failure;
    }

    hantek_config_t restored;

    operation = "Checking configuration restoration";
    rc = hantek_get_config(device, &restored);

    if (rc != HANTEK_OK)
        goto failure;

    if (!configs_equal(&original, &restored)) {

        rc = HANTEK_ERR_INVALID_STATE;
        goto failure;
    }

    fprintf(stderr, "Configuration restoration: PASS\n");

    int64_t timestamp;

    operation = "Reading calibration timestamp";
    rc = hantek_zero_get_timestamp(device, &timestamp);

    if (rc != HANTEK_OK)
        goto failure;

    operation = "Saving runtime calibration";
    rc = hantek_zero_save(device, runtime_filename);

    if (rc != HANTEK_OK)
        goto failure;

    fprintf(stderr, "Calibration timestamp:    %" PRId64 "\n"
                    "Runtime calibration saved: %s\n",
            timestamp, runtime_filename);

    operation = "Persistence verification";
    rc = verify_saved(device, &original, runtime_filename, timestamp);

    if (rc != HANTEK_OK)
        goto failure;

    fprintf(stderr, "Persistence verification: PASS\n");

    exit_code = EXIT_SUCCESS;
    goto cleanup;

failure:
    fprintf(stderr, "%s failed: %d\n", operation, rc);

cleanup:
    hantek_destroy(device);
    return exit_code;
}
