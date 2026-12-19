
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <math.h>

#include "hantek.h"

#define CAPTURE_TIMEOUT_MS  2000
#define CAPTURE_REPEATS     5
#define SETTLING_CAPTURES   1

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

typedef struct {
    uint8_t min;
    uint8_t max;

    uint32_t samples;

    double mean;
    double stddev;
} sample_stats_t;

typedef struct {
    hantek_vdiv_t value;
    const char *name;
} range_entry_t;

static const range_entry_t ranges[] = {
    { HANTEK_VDIV_2MV,   "2mV"   },
    { HANTEK_VDIV_5MV,   "5mV"   },
    { HANTEK_VDIV_10MV,  "10mV"  },
    { HANTEK_VDIV_20MV,  "20mV"  },
    { HANTEK_VDIV_50MV,  "50mV"  },
    { HANTEK_VDIV_100MV, "100mV" },
    { HANTEK_VDIV_200MV, "200mV" },
    { HANTEK_VDIV_500MV, "500mV" },
    { HANTEK_VDIV_1V,    "1V"    },
    { HANTEK_VDIV_2V,    "2V"    },
    { HANTEK_VDIV_5V,    "5V"    },
    { HANTEK_VDIV_10V,   "10V"   }
};

typedef struct {
    unsigned mode;
    uint8_t timebase;
} mode_entry_t;

static const mode_entry_t modes[] = {
    { 1,  6 },
    { 2,  7 },
    { 4, 15 }
};

static const uint8_t positions[] = {
    0, 64, 128, 192, 255
};

static uint8_t waveform[HANTEK_MAX_FRAME_BYTES];

static void select_channel(
    hantek_config_t *config,
    unsigned channel)
{
    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS;
         ch++) {

        config->channels[ch].enabled =
            (ch == channel);
    }

    config->trigger.source = channel;
}

static int calculate_stats(
    const hantek_frame_t *frame,
    unsigned channel,
    sample_stats_t *stats)
{
    if (!frame || !stats || frame->sample_count == 0)
        return HANTEK_ERR_INVALID_PARAMETER;

    double sum = 0.0;
    double sum_sq = 0.0;

    uint8_t min = UINT8_MAX;
    uint8_t max = 0;

    for (uint32_t i = 0; i < frame->sample_count; i++) {

        uint8_t sample;

        int rc = hantek_frame_get_sample(
            frame, channel, i, &sample);

        if (rc != HANTEK_OK)
            return rc;

        if (sample < min)
            min = sample;

        if (sample > max)
            max = sample;

        sum += sample;
        sum_sq += (double)sample * sample;
    }

    double mean = sum / frame->sample_count;

    double variance =
        sum_sq / frame->sample_count - mean * mean;

    *stats = (sample_stats_t) {
        .min = min,
        .max = max,
        .samples = frame->sample_count,
        .mean = mean,
        .stddev = sqrt(fmax(variance, 0.0))
    };

    return HANTEK_OK;
}


static int characterize_position(
    hantek_device_t *device,
    const hantek_config_t *config,
    const char *range_name,
    unsigned channel,
    unsigned mode)
{
    hantek_frame_t frame;

    int rc = hantek_configure(device, config);

    if (rc != HANTEK_OK)
        return rc;

    /*
     * Discard initial acquisitions after
     * hardware reconfiguration.
     */
    for (unsigned i = 0; i < SETTLING_CAPTURES; i++) {

        rc = hantek_capture(
            device,
            waveform,
            sizeof(waveform),
            CAPTURE_TIMEOUT_MS,
            &frame);

        if (rc != HANTEK_OK)
            return rc;
    }

    for (unsigned i = 0; i < CAPTURE_REPEATS; i++) {

        sample_stats_t stats;

        rc = hantek_capture(
            device,
            waveform,
            sizeof(waveform),
            CAPTURE_TIMEOUT_MS,
            &frame);

        if (rc != HANTEK_OK)
            return rc;

        rc = calculate_stats(&frame, channel, &stats);

        if (rc != HANTEK_OK)
            return rc;

        double reference_zero =
            frame.scaling[channel].zero_code;

        double zero_error =
            stats.mean - reference_zero;

        printf(
            "%u,%u,%s,%u,%u,%u,"
            "%.6f,%.6f,%u,%u,%.6f,%.6f,%u\n",

            channel + 1,
            mode,
            range_name,
            (unsigned)config->channels[channel].position,
            i + 1,
            (unsigned)stats.samples,
            stats.mean,
            stats.stddev,
            (unsigned)stats.min,
            (unsigned)stats.max,
            reference_zero,
            zero_error,
            (unsigned)frame.triggered
        );

        fflush(stdout);
    }

    return HANTEK_OK;
}


int main(void)
{
    hantek_device_t *device = NULL;
    hantek_device_info_t info;
    hantek_config_t config;

    int rc = hantek_create(&device);

    if (rc != HANTEK_OK)
        goto fail;

    rc = hantek_open(device);

    if (rc != HANTEK_OK)
        goto fail;

    rc = hantek_get_info(device, &info);

    if (rc != HANTEK_OK)
        goto fail;

    fprintf(stderr, "Device: %s\n", info.name);
    fprintf(stderr, "Serial: %s\n", info.serial);

    rc = hantek_config_default(&config);

    if (rc != HANTEK_OK)
        goto fail;

    config.trigger.level = 128;
    config.trigger.sweep = HANTEK_TRIGGER_AUTO;

    printf(
        "channel,mode,vdiv,position,repeat,samples,"
        "mean,stddev,min,max,"
        "reference_zero,zero_error,triggered\n"
    );

    for (size_t m = 0; m < ARRAY_SIZE(modes); m++) {

       config.timebase = modes[m].timebase;

       for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS;
             ch++) {

          select_channel(&config, ch);

          config.channels[ch].coupling =
             HANTEK_COUPLING_DC;

          for (size_t r = 0;
                r < ARRAY_SIZE(ranges);
                r++) {

             config.channels[ch].vdiv =
                ranges[r].value;

             for (size_t p = 0;
                   p < ARRAY_SIZE(positions);
                   p++) {

                config.channels[ch].position =
                   positions[p];

                fprintf(
                      stderr,
                      "CH%u, mode=%u, "
                      "range=%s, position=%u\n",
                      ch + 1,
                      modes[m].mode,
                      ranges[r].name,
                      (unsigned)positions[p]
                      );

                rc = characterize_position(
                      device,
                      &config,
                      ranges[r].name,
                      ch,
                      modes[m].mode
                      );

                if (rc != HANTEK_OK)
                   goto fail;
             }
          }
       }
    }

    hantek_destroy(device);

    fprintf(stderr, "Characterization completed\n");

    return EXIT_SUCCESS;

fail:

    fprintf(stderr, "Error: %d\n", rc);

    hantek_destroy(device);

    return EXIT_FAILURE;
}

