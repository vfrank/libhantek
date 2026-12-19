#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>

#include "hantek.h"
#include "hantek_error.h"

#include "config.h"
#include "scaling.h"
#include "vertical_calibration.h"
#include "calibration_csv.h"

#define CAPTURE_REPEATS     5
#define CAPTURE_TIMEOUT_MS  2000

static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];

static hantek_vertical_calibration_table_t calibration;

static const char *const vdiv_names[] = {
    "2mV", "5mV", "10mV",
    "20mV", "50mV", "100mV",
    "200mV", "500mV",
    "1V", "2V", "5V", "10V"
};

typedef struct {
    uint64_t count;

    double mean;
    double stddev;

    uint8_t min;
    uint8_t max;
} measurement_t;

static int measure(
    hantek_device_t *device,
    unsigned channel,
    measurement_t *result)
{
    hantek_frame_t frame;

    double sum = 0.0;
    double sum_sq = 0.0;

    *result = (measurement_t){
        .min = 255,
        .max = 0
    };

    /* Discard settling capture. */

    int rc = hantek_capture(
        device,
        buffer,
        sizeof(buffer),
        CAPTURE_TIMEOUT_MS,
        &frame);

    if (rc != HANTEK_OK)
        return rc;

    /* Record measurement captures. */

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

            rc = hantek_frame_get_sample(
                &frame,
                channel,
                i,
                &sample);

            if (rc != HANTEK_OK)
                return rc;

            sum += sample;
            sum_sq += (double)sample * sample;

            if (sample < result->min)
                result->min = sample;

            if (sample > result->max)
                result->max = sample;

            result->count++;
        }
    }

    if (result->count == 0)
        return HANTEK_ERR_PROTOCOL;

    result->mean = sum / result->count;

    double variance =
        sum_sq / result->count -
        result->mean * result->mean;

    result->stddev = sqrt(fmax(0.0, variance));

    return HANTEK_OK;
}

static int validate_configuration(
    hantek_device_t *device,
    const hantek_config_t *cfg,
    unsigned channel)
{
    int rc = hantek_configure(device, cfg);

    if (rc != HANTEK_OK)
        return rc;

    measurement_t measurement;

    rc = measure(device, channel, &measurement);

    if (rc != HANTEK_OK)
        return rc;

    const hantek_channel_config_t *ch =
        &cfg->channels[channel];

    uint8_t mode = hantek_config_channel_mode(cfg);

    const hantek_vertical_calibration_t *entry =
        hantek_vertical_calibration_get(
            &calibration,
            channel,
            ch->vdiv,
            mode);

    if (entry == NULL || !entry->offset_valid)
        return HANTEK_ERR_INCOMPLETE_CALIBRATION;

    hantek_scaling_t reference;
    hantek_scaling_t calibrated;

    rc = hantek_scaling_init(
        &reference,
        ch,
        mode);

    if (rc != HANTEK_OK)
        return rc;

    rc = hantek_scaling_init_calibrated(
        &calibrated,
        ch,
        mode,
        entry);

    if (rc != HANTEK_OK)
        return rc;

    bool in_range =
        ch->position >= entry->position_min &&
        ch->position <= entry->position_max;

    bool saturated =
        measurement.min == 0 ||
        measurement.max == 255;

    double reference_error =
        measurement.mean - reference.zero_code;

    double calibrated_error =
        measurement.mean - calibrated.zero_code;

    double reference_mv =
        reference_error *
        reference.volts_per_count * 1000.0;

    double calibrated_mv =
        calibrated_error *
        calibrated.volts_per_count * 1000.0;

    printf(
        "%u,%u,%s,%u,%llu,"
        "%.9f,%.9f,%u,%u,"
        "%.9f,%.9f,"
        "%.9f,%.9f,"
        "%.9f,%.9f,"
        "%u,%u,%u,%u\n",

        channel + 1,
        (unsigned)mode,
        vdiv_names[ch->vdiv],
        (unsigned)ch->position,

        (unsigned long long)measurement.count,

        measurement.mean,
        measurement.stddev,

        (unsigned)measurement.min,
        (unsigned)measurement.max,

        reference.zero_code,
        calibrated.zero_code,

        reference_error,
        calibrated_error,

        reference_mv,
        calibrated_mv,

        (unsigned)entry->position_min,
        (unsigned)entry->position_max,

        (unsigned)in_range,
        (unsigned)saturated);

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

    static const struct {
        uint8_t mode;
        uint8_t timebase;
    } modes[] = {
        {1, 6},
        {2, 7},
        {4, 15}
    };

    static const uint8_t positions[] = {
        32, 96, 160, 224
    };

    hantek_device_t *device = NULL;
    hantek_device_info_t info;
    hantek_config_t cfg;

    unsigned completed = 0;

    hantek_vertical_calibration_init(&calibration);

    int rc = hantek_calibration_csv_load_offset(
        argv[1],
        &calibration);

    if (rc != HANTEK_OK)
        goto cleanup;

    rc = hantek_create(&device);

    if (rc != HANTEK_OK)
        goto cleanup;

    rc = hantek_open(device);

    if (rc != HANTEK_OK)
        goto cleanup;

    rc = hantek_get_info(device, &info);

    if (rc != HANTEK_OK)
        goto cleanup;

    fprintf(stderr, "Device: %s\n", info.name);
    fprintf(stderr, "Serial: %s\n", info.serial);

    rc = hantek_config_default(&cfg);

    if (rc != HANTEK_OK)
        goto cleanup;

    cfg.trigger.sweep = HANTEK_TRIGGER_AUTO;

    /* CSV header. */

    printf(
        "channel,mode,vdiv,position,samples,"
        "mean,stddev,min,max,"
        "reference_zero,calibrated_zero,"
        "reference_error,calibrated_error,"
        "reference_mv,calibrated_mv,"
        "position_min,position_max,"
        "in_range,saturated\n");

    for (unsigned m = 0; m < 3; m++) {

        cfg.timebase = modes[m].timebase;

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS;
             ch++) {

            /* Enable only the measured channel. */

            for (unsigned i = 0;
                 i < HANTEK_MAX_CHANNELS;
                 i++) {

                cfg.channels[i].enabled = (i == ch);
            }

            cfg.trigger.source = ch;

            cfg.channels[ch].coupling =
                HANTEK_COUPLING_DC;

            if (hantek_config_channel_mode(&cfg)
                    != modes[m].mode) {

                rc = HANTEK_ERR_INVALID_STATE;
                goto cleanup;
            }

            for (unsigned v = 0;
                 v < HANTEK_VDIV_COUNT;
                 v++) {

                cfg.channels[ch].vdiv =
                    (hantek_vdiv_t)v;

                for (unsigned p = 0; p < 4; p++) {

                    cfg.channels[ch].position =
                        positions[p];

                    rc = validate_configuration(
                        device,
                        &cfg,
                        ch);

                    if (rc != HANTEK_OK)
                        goto cleanup;

                    completed++;

                    fflush(stdout);

                    fprintf(stderr,
                        "\rProgress: %u/576 "
                        "CH%u mode=%u %s pos=%u    ",
                        completed,
                        ch + 1,
                        (unsigned)modes[m].mode,
                        vdiv_names[v],
                        (unsigned)positions[p]);
                }
            }
        }
    }

cleanup:

    fprintf(stderr, "\n");

    hantek_destroy(device);

    if (rc != HANTEK_OK) {

        fprintf(stderr,
            "Error: %d after %u configurations\n",
            rc,
            completed);

        return EXIT_FAILURE;
    }

    fprintf(stderr,
        "Validation completed: %u configurations\n",
        completed);

    return EXIT_SUCCESS;
}

