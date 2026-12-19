#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdbool.h>
#include <math.h>

#include "hantek.h"
#include "statistics.h"


#define CAPTURE_TIMEOUT_MS  2000
#define MEASUREMENT_REPEATS 5
#define SETTLING_CAPTURES   1
#define VALIDATION_TIMEBASE 15


static uint8_t waveform[HANTEK_MAX_FRAME_BYTES];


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


typedef struct {

    hantek_statistics_t raw;

    double zero_code;
    double volts_per_count;

    double correction;

    bool correction_valid;
    bool saturated;

} channel_result_t;


typedef struct {

    channel_result_t results
        [HANTEK_MAX_CHANNELS]
        [HANTEK_VDIV_COUNT];

} sweep_result_t;


static sweep_result_t before;
static sweep_result_t after;

static int measure_range(
    hantek_device_t *device,
    channel_result_t results[HANTEK_MAX_CHANNELS])
{
    hantek_frame_t frame;

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        results[ch] = (channel_result_t){0};

        hantek_statistics_init(
            &results[ch].raw);
    }

    /*
     * Discard settling frames.
     */

    for (unsigned i = 0;
         i < SETTLING_CAPTURES; i++) {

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
     * Collect measurement frames.
     */

    for (unsigned repeat = 0;
         repeat < MEASUREMENT_REPEATS;
         repeat++) {

        int rc = hantek_capture(
            device,
            waveform,
            sizeof(waveform),
            CAPTURE_TIMEOUT_MS,
            &frame);

        if (rc != HANTEK_OK)
            return rc;

        if (frame.channel_mask != 0x0F ||
            frame.sample_count == 0)

            return HANTEK_ERR_PROTOCOL;

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS; ch++) {

            channel_result_t *result =
                &results[ch];

            if (repeat == 0) {

                result->zero_code =
                    frame.scaling[ch].zero_code;

                result->volts_per_count =
                    frame.scaling[ch].volts_per_count;

            } else {

                if (result->zero_code !=
                        frame.scaling[ch].zero_code ||

                    result->volts_per_count !=
                        frame.scaling[ch].volts_per_count)

                    return HANTEK_ERR_INVALID_STATE;
            }

            for (uint32_t i = 0;
                 i < frame.sample_count; i++) {

                uint8_t sample;

                rc = hantek_frame_get_sample(
                    &frame,
                    ch,
                    i,
                    &sample);

                if (rc != HANTEK_OK)
                    return rc;

                if (sample == 0 || sample == 255)
                    result->saturated = true;

                rc = hantek_statistics_add(
                    &result->raw,
                    (double)sample);

                if (rc != HANTEK_OK)
                    return rc;
            }
        }
    }

    /*
     * Obtain active runtime corrections.
     */

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        int rc = hantek_zero_get(
            device,
            ch,
            &results[ch].correction);

        if (rc == HANTEK_OK) {

            results[ch].correction_valid = true;

        } else if (rc == HANTEK_ERR_INVALID_STATE) {

            results[ch].correction_valid = false;

        } else {

            return rc;
        }
    }

    return HANTEK_OK;
}

static int run_sweep(
    hantek_device_t *device,
    const char *stage,
    sweep_result_t *sweep)
{
    hantek_config_t cfg;

    int rc = hantek_config_default(&cfg);

    if (rc != HANTEK_OK)
        return rc;

    cfg.timebase = VALIDATION_TIMEBASE;

    cfg.trigger.source = 0;
    cfg.trigger.level = 128;
    cfg.trigger.sweep = HANTEK_TRIGGER_AUTO;
    cfg.trigger.slope = HANTEK_TRIGGER_RISING;
    cfg.trigger.horizontal_position_percent = 50.0;

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        cfg.channels[ch].enabled = true;
        cfg.channels[ch].position = 128;
        cfg.channels[ch].coupling =
            HANTEK_COUPLING_DC;

        cfg.channels[ch].bandwidth_limit = false;
    }

    for (unsigned v = 0;
         v < HANTEK_VDIV_COUNT; v++) {

        fprintf(stderr,
            "%s: %s\n",
            stage,
            vdiv_names[v]);

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS; ch++) {

            cfg.channels[ch].vdiv =
                (hantek_vdiv_t)v;
        }

        rc = hantek_configure(device, &cfg);

        if (rc != HANTEK_OK)
            return rc;

        channel_result_t results[HANTEK_MAX_CHANNELS];

        rc = measure_range(device, results);

        if (rc != HANTEK_OK)
            return rc;

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS; ch++) {

            sweep->results[ch][v] = results[ch];
        }
    }

    return HANTEK_OK;
}

static int print_comparison(void)
{
    double sum_before = 0.0;
    double sum_after = 0.0;

    double max_before = 0.0;
    double max_after = 0.0;

    double max_scaling_error = 0.0;

    unsigned count = 0;
    unsigned improved = 0;
    unsigned within_one_count = 0;

    unsigned loaded = 0;
    unsigned saturated = 0;

    bool unexpected_before = false;

    printf(
        "channel,vdiv,"
        "mean_before,mean_after,"
        "zero_before,zero_after,"
        "correction,"
        "error_before,error_after,"
        "mv_before,mv_after,"
        "noise_before,noise_after,"
        "scaling_error,"
        "correction_valid,saturated\n");

    for (unsigned v = 0;
         v < HANTEK_VDIV_COUNT; v++) {

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS; ch++) {

            const channel_result_t *a =
                &before.results[ch][v];

            const channel_result_t *b =
                &after.results[ch][v];

            double ea =
                a->raw.mean - a->zero_code;

            double eb =
                b->raw.mean - b->zero_code;

            double mva =
                ea * a->volts_per_count * 1000.0;

            double mvb =
                eb * b->volts_per_count * 1000.0;

            double noise_a =
                hantek_statistics_stddev(&a->raw);

            double noise_b =
                hantek_statistics_stddev(&b->raw);

            double scaling_error =
                (b->zero_code - a->zero_code)
                - b->correction;

            bool sat =
                a->saturated || b->saturated;

            printf(
                "%u,%s,"
                "%.9f,%.9f,"
                "%.9f,%.9f,"
                "%.9f,"
                "%.9f,%.9f,"
                "%.9f,%.9f,"
                "%.9f,%.9f,"
                "%.12g,"
                "%u,%u\n",

                ch + 1,
                vdiv_names[v],

                a->raw.mean,
                b->raw.mean,

                a->zero_code,
                b->zero_code,

                b->correction,

                ea,
                eb,

                mva,
                mvb,

                noise_a,
                noise_b,

                scaling_error,

                (unsigned)b->correction_valid,
                (unsigned)sat);

            if (a->correction_valid)
                unexpected_before = true;

            if (b->correction_valid)
                loaded++;

            if (sat)
                saturated++;

            if (fabs(scaling_error) >
                max_scaling_error)

                max_scaling_error =
                    fabs(scaling_error);

            if (sat || !b->correction_valid)
                continue;

            sum_before += ea * ea;
            sum_after += eb * eb;

            if (fabs(ea) > max_before)
                max_before = fabs(ea);

            if (fabs(eb) > max_after)
                max_after = fabs(eb);

            if (fabs(eb) < fabs(ea))
                improved++;

            if (fabs(eb) <= 1.0)
                within_one_count++;

            count++;
        }
    }

    fprintf(stderr, "\nValidation summary\n");

    fprintf(stderr,
        "Loaded corrections: %u / %u\n",
        loaded,
        HANTEK_MAX_CHANNELS * HANTEK_VDIV_COUNT);

    fprintf(stderr,
        "Saturated comparisons: %u\n",
        saturated);

    fprintf(stderr,
        "Valid comparisons: %u\n",
        count);

    fprintf(stderr,
        "Maximum scaling error: %.12g counts\n",
        max_scaling_error);

    if (count > 0) {

        double rms_before =
            sqrt(sum_before / count);

        double rms_after =
            sqrt(sum_after / count);

        fprintf(stderr,
            "RMS error before: %.6f counts\n",
            rms_before);

        fprintf(stderr,
            "RMS error after:  %.6f counts\n",
            rms_after);

        fprintf(stderr,
            "Maximum error before: %.6f counts\n",
            max_before);

        fprintf(stderr,
            "Maximum error after:  %.6f counts\n",
            max_after);

        fprintf(stderr,
            "Improved entries: %u / %u\n",
            improved,
            count);

        fprintf(stderr,
            "Within one ADC count: %u / %u\n",
            within_one_count,
            count);
    }

    if (unexpected_before ||
        loaded != HANTEK_MAX_CHANNELS *
                  HANTEK_VDIV_COUNT ||
        max_scaling_error > 1e-9) {

        fprintf(stderr,
            "Persistence verification: FAIL\n");

        return HANTEK_ERR_BAD_CALIBRATION;
    }

    fprintf(stderr,
        "Persistence verification: PASS\n");

    return HANTEK_OK;
}

int main(int argc, char **argv)
{
    if (argc != 3) {

        fprintf(stderr,
            "Usage: %s <offset.csv> "
            "<runtime_zero.csv>\n",
            argv[0]);

        return EXIT_FAILURE;
    }

    hantek_device_t *device = NULL;

    int rc = hantek_create(&device);

    if (rc != HANTEK_OK)
        goto cleanup;

    rc = hantek_open(device);

    if (rc != HANTEK_OK)
        goto cleanup;

    hantek_device_info_t info;

    rc = hantek_get_info(device, &info);

    if (rc != HANTEK_OK)
        goto cleanup;

    fprintf(stderr,
        "Device serial: %s\n",
        info.serial);

    rc = hantek_load_offset_calibration(
        device,
        argv[1]);

    if (rc != HANTEK_OK)
        goto cleanup;

    fprintf(stderr,
        "\nDisconnect external signals.\n"
        "Ground all four inputs.\n"
        "Press ENTER to start.\n");

    if (getchar() == EOF) {

        rc = HANTEK_ERR_FILE_IO;

        goto cleanup;
    }

    /*
     * Measure without runtime correction.
     */

    rc = run_sweep(
        device,
        "BEFORE",
        &before);

    if (rc != HANTEK_OK)
        goto cleanup;

    /*
     * Load previously saved corrections.
     */

    rc = hantek_zero_load(
        device,
        argv[2]);

    if (rc != HANTEK_OK)
        goto cleanup;

    int64_t timestamp;

    rc = hantek_zero_get_timestamp(
        device,
        &timestamp);

    if (rc != HANTEK_OK)
        goto cleanup;

    fprintf(stderr,
        "\nRuntime calibration loaded.\n"
        "Calibration timestamp: %" PRId64 "\n\n",
        timestamp);

    /*
     * Measure with restored corrections.
     */

    rc = run_sweep(
        device,
        "AFTER",
        &after);

    if (rc != HANTEK_OK)
        goto cleanup;

    rc = print_comparison();

cleanup:

    hantek_destroy(device);

    if (rc != HANTEK_OK) {

        fprintf(stderr,
            "Validation failed: %d\n",
            rc);

        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}

