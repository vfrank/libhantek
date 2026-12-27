#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <inttypes.h>
#include <string.h>

#include "hantek.h"
#include "config.h"
#include "zero_measurement.h"

#define CAPTURE_TIMEOUT_MS  2000u
#define SETTLING_CAPTURES   1u
#define MEASUREMENT_REPEATS 5u
#define HARDWARE_POSITION   128u

#define REPEAT_PASSES       4u
#define REPEAT_SETTLING     5u
#define REPEAT_MEASUREMENTS 20u

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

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

    uint8_t mode;
    uint8_t mask;
    uint8_t timebase;

} test_config_t;


static const test_config_t test_configs[] = {

    /* ADC mode 1 */

    { 1, 0x01, 3 },
    { 1, 0x02, 3 },
    { 1, 0x04, 3 },
    { 1, 0x08, 3 },

    /* ADC mode 2 */

    { 2, 0x03, 4 },
    { 2, 0x0C, 4 },

    /* ADC mode 4 */

    { 4, 0x0F, 15 }
};


/*
 * Compare all mode-2 routing combinations at the same
 * timebase. Single-channel mode 2 requires index 7.
 */

static const test_config_t routing_configs[] = {
    { 2, 0x01, 7 },
    { 2, 0x02, 7 },
    { 2, 0x04, 7 },
    { 2, 0x08, 7 },
    { 2, 0x03, 7 },
    { 2, 0x05, 7 },
    { 2, 0x06, 7 },
    { 2, 0x09, 7 },
    { 2, 0x0A, 7 },
    { 2, 0x0C, 7 }
};

static const hantek_vdiv_t routing_ranges[] = {
    HANTEK_VDIV_2MV,
    HANTEK_VDIV_50MV,
    HANTEK_VDIV_1V
};


static int prepare_config(
    hantek_config_t *cfg,
    const test_config_t *test,
    hantek_vdiv_t vdiv,
    bool bandwidth_limit)
{
    int rc = hantek_config_default(cfg);

    if (rc != HANTEK_OK)
        return rc;

    cfg->timebase = test->timebase;

    bool source_selected = false;

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS;
         ch++) {

        hantek_channel_config_t *channel =
            &cfg->channels[ch];

        channel->enabled =
            (test->mask & (1u << ch)) != 0;

        channel->vdiv = vdiv;

        channel->position = HARDWARE_POSITION;

        channel->coupling = HANTEK_COUPLING_DC;

        channel->bandwidth_limit =
            bandwidth_limit;

        if (channel->enabled &&
            !source_selected) {

            cfg->trigger.source = (uint8_t)ch;

            source_selected = true;
        }
    }

    cfg->trigger.level = 128;

    cfg->trigger.sweep = HANTEK_TRIGGER_AUTO;

    cfg->trigger.slope = HANTEK_TRIGGER_RISING;

    cfg->trigger.horizontal_position_percent =
        50.0;

    if (hantek_config_channel_mode(cfg) !=
        test->mode)

        return HANTEK_ERR_INVALID_PARAMETER;

    return hantek_config_validate(cfg);
}


static int measure(
    hantek_device_t *device,
    uint8_t expected_mask,
    unsigned settling_captures,
    unsigned measurement_repeats,
    hantek_zero_measurement_t *measurement,
    hantek_scaling_t scaling[HANTEK_MAX_CHANNELS])
{
    hantek_frame_t frame;

    hantek_zero_measurement_init(measurement);

    /* Discard settling frames. */

    for (unsigned i = 0;
         i < settling_captures;
         i++) {

        int rc = hantek_capture(
            device,
            waveform,
            sizeof(waveform),
            CAPTURE_TIMEOUT_MS,
            &frame);

        if (rc != HANTEK_OK)
            return rc;
    }

    /* Collect measurement frames. */

    for (unsigned i = 0;
         i < measurement_repeats;
         i++) {

        int rc = hantek_capture(
            device,
            waveform,
            sizeof(waveform),
            CAPTURE_TIMEOUT_MS,
            &frame);

        if (rc != HANTEK_OK)
            return rc;

        if (frame.channel_mask != expected_mask ||
            frame.sample_count == 0)

            return HANTEK_ERR_PROTOCOL;

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS;
             ch++) {

            if (!(expected_mask & (1u << ch)))
                continue;

            if (i == 0) {

                scaling[ch] = frame.scaling[ch];

            } else if (
                scaling[ch].volts_per_count !=
                frame.scaling[ch].volts_per_count) {

                return HANTEK_ERR_INVALID_STATE;
            }
        }

        rc = hantek_zero_measurement_add_frame(
            measurement,
            &frame);

        if (rc != HANTEK_OK)
            return rc;
    }

    return HANTEK_OK;
}


static void print_results(
    const test_config_t *test,
    unsigned vdiv,
    bool bandwidth_limit,
    const hantek_zero_measurement_t *measurement,
    const hantek_scaling_t scaling[HANTEK_MAX_CHANNELS],
    unsigned pass)
{
    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS;
         ch++) {

        if (!(test->mask & (1u << ch)))
            continue;

        const hantek_zero_channel_measurement_t *r =
            &measurement->channels[ch];

        double residual =
            r->samples.mean - r->static_zero;

        double residual_mv =
            residual *
            scaling[ch].volts_per_count *
            1000.0;

        double correction = 0.0;

        int rc =
            hantek_zero_measurement_get_correction(
                measurement,
                ch,
                &correction);

        printf(
            "%u,%s,%u,0x%02X,%u,%u,%u,"
            "%" PRIu64 ",%u,"
            "%.6f,%.6f,%.6f,"
            "%.6f,%.6f,%.6f,"
            "%.0f,%.0f,%u,%u",

            ch + 1u,
            vdiv_names[vdiv],

            (unsigned)test->mode,
            (unsigned)test->mask,
            (unsigned)test->timebase,
            HARDWARE_POSITION,
            (unsigned)bandwidth_limit,

            (uint64_t)r->samples.count,
            measurement->frame_count,

            r->samples.mean,
            r->static_zero,
            residual,
            residual_mv,

            hantek_statistics_stddev(
                &r->samples),

            hantek_statistics_stddev(
                &r->frame_means),

            r->samples.min,
            r->samples.max,

            (unsigned)r->saturated,
            (unsigned)(rc == HANTEK_OK));

        if (pass != 0)
            printf(",%u", pass);

        putchar('\n');
    }

    fflush(stdout);
}


static int run_case(
    hantek_device_t *device,
    const test_config_t *test,
    hantek_vdiv_t vdiv,
    bool bandwidth_limit,
    unsigned index,
    unsigned total,
    unsigned pass)
{
    hantek_config_t cfg;

    int rc = prepare_config(
        &cfg,
        test,
        vdiv,
        bandwidth_limit);

    if (rc != HANTEK_OK)
        return rc;

    fprintf(
        stderr,
        "[%u/%u] mode=%u mask=0x%02X %s BW=%s\n",
        index,
        total,
        (unsigned)test->mode,
        (unsigned)test->mask,
        vdiv_names[vdiv],
        bandwidth_limit ? "ON" : "OFF");

    rc = hantek_configure(device, &cfg);

    if (rc != HANTEK_OK)
        return rc;

    hantek_zero_measurement_t measurement;

    hantek_scaling_t scaling[HANTEK_MAX_CHANNELS] = {0};

    rc = measure(
        device,
        test->mask,
        pass ? REPEAT_SETTLING : SETTLING_CAPTURES,
        pass ? REPEAT_MEASUREMENTS : MEASUREMENT_REPEATS,
        &measurement,
        scaling);

    if (rc != HANTEK_OK)
        return rc;

    print_results(
        test,
        vdiv,
        bandwidth_limit,
        &measurement,
        scaling,
        pass);

    return HANTEK_OK;
}


static int run_sweep(
    hantek_device_t *device,
    bool routing,
    bool repeat)
{
    unsigned completed = 0;

    printf(
        "channel,vdiv,mode,mask,timebase,"
        "position,bw_limit,"
        "samples,frames,"
        "mean,static_zero,residual,residual_mv,"
        "stddev,frame_mean_stddev,"
        "min,max,saturated,valid");

    if (repeat)
        printf(",pass");

    putchar('\n');

    if (repeat) {

        const unsigned total =
            REPEAT_PASSES * 2u * ARRAY_SIZE(routing_configs);

        /*
         * Forward passes: BW OFF then ON, masks forward.
         * Reverse passes: BW ON then OFF, masks reversed.
         * This balances configuration order over four passes.
         */

        for (unsigned pass = 1; pass <= REPEAT_PASSES; pass++) {

            bool reverse = (pass % 2u) == 0;

            fprintf(stderr, "\nPass %u/%u (%s)\n",
                    pass, REPEAT_PASSES,
                    reverse ? "reverse" : "forward");

            for (unsigned b = 0; b < 2; b++) {

                unsigned bw = reverse ? 1u - b : b;

                for (size_t i = 0;
                     i < ARRAY_SIZE(routing_configs); i++) {

                    size_t t = reverse
                        ? ARRAY_SIZE(routing_configs) - 1u - i
                        : i;

                    int rc = run_case(
                        device,
                        &routing_configs[t],
                        HANTEK_VDIV_2MV,
                        bw != 0,
                        completed + 1u,
                        total,
                        pass);

                    if (rc != HANTEK_OK)
                        return rc;

                    completed++;
                }
            }
        }

    } else if (routing) {

        const unsigned total =
            ARRAY_SIZE(routing_configs) *
            ARRAY_SIZE(routing_ranges) * 2u;

        /*
         * Keep measurements of all masks for a given
         * voltage range and BW close together in time.
         * Singles come first, followed by the pairs.
         */

        for (size_t v = 0;
             v < ARRAY_SIZE(routing_ranges); v++) {

            for (unsigned bw = 0; bw < 2; bw++) {

                for (size_t t = 0;
                     t < ARRAY_SIZE(routing_configs); t++) {

                    int rc = run_case(
                        device,
                        &routing_configs[t],
                        routing_ranges[v],
                        bw != 0,
                        completed + 1u,
                        total,
                        0);

                    if (rc != HANTEK_OK)
                        return rc;

                    completed++;
                }
            }
        }

    } else {

        /* Preserve the original characterization sweep. */

        const unsigned total =
            ARRAY_SIZE(test_configs) *
            HANTEK_VDIV_COUNT * 2u;

        for (size_t t = 0;
             t < ARRAY_SIZE(test_configs); t++) {

            for (unsigned v = 0;
                 v < HANTEK_VDIV_COUNT; v++) {

                for (unsigned bw = 0; bw < 2; bw++) {

                    int rc = run_case(
                        device,
                        &test_configs[t],
                        (hantek_vdiv_t)v,
                        bw != 0,
                        completed + 1u,
                        total,
                        0);

                    if (rc != HANTEK_OK)
                        return rc;

                    completed++;
                }
            }
        }
    }

    return HANTEK_OK;
}


int main(int argc, char **argv)
{
    if (argc > 2) {

        fprintf(
            stderr,
            "Usage: %s [offset.csv | --routing | --routing-repeat]\n",
            argv[0]);

        return EXIT_FAILURE;
    }

    bool routing =
        argc == 2 && strcmp(argv[1], "--routing") == 0;

    bool repeat =
        argc == 2 && strcmp(argv[1], "--routing-repeat") == 0;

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

    fprintf(
        stderr,
        "Device serial: %s\n",
        info.serial);

    if (argc == 2 && !routing && !repeat) {

        rc = hantek_load_offset_calibration(
            device,
            argv[1]);

        if (rc != HANTEK_OK)
            goto cleanup;

        fprintf(
            stderr,
            "Static calibration loaded: %s\n",
            argv[1]);

    } else {

        fprintf(
            stderr,
            "Using reference scaling coefficients.\n");
    }

    if (repeat) {

        fprintf(
            stderr,
            "Mode-2 routing repeatability at 2mV/div.\n"
            "Warm up the oscilloscope for 15-20 minutes.\n"
            "Passes: %u; settling: %u; measurements: %u\n",
            REPEAT_PASSES, REPEAT_SETTLING,
            REPEAT_MEASUREMENTS);

    } else if (routing) {

        fprintf(
            stderr,
            "Mode-2 ADC routing characterization.\n");
    }

    fprintf(
        stderr,
        "\nDisconnect external signals.\n"
        "Ground ALL FOUR inputs.\n"
        "Hardware position: %u\n"
        "Press ENTER to start.\n",
        HARDWARE_POSITION);

    if (getchar() == EOF) {

        rc = HANTEK_ERR_FILE_IO;

        goto cleanup;
    }

    rc = run_sweep(device, routing, repeat);

cleanup:

    hantek_destroy(device);

    if (rc != HANTEK_OK) {

        fprintf(
            stderr,
            "Characterization failed: %d\n",
            rc);

        return EXIT_FAILURE;
    }

    fprintf(
        stderr,
        "Characterization completed.\n");

    return EXIT_SUCCESS;
}
