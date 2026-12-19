#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#include "hantek.h"


static uint8_t waveform[HANTEK_MAX_FRAME_BYTES];


int main(int argc, char * argv[])
{
    hantek_device_t *device = NULL;

    hantek_config_t config;
    hantek_device_info_t info;
    hantek_frame_t frame;

    int rc;

    unsigned long position = 128;

    if (argc > 2) {
       fprintf(stderr, "Usage: %s [position]\n", argv[0]);
       return EXIT_FAILURE;
    }

    if (argc == 2) {

       char *end;

       position = strtoul(argv[1], &end, 10);

       if (end == argv[1] ||
             *end != '\0' ||
             position > 255) {

          fprintf(stderr, "Invalid vertical position\n");

          return EXIT_FAILURE;
       }
    }

    rc = hantek_create(&device);

    if (rc != HANTEK_OK)
        goto fail;

    rc = hantek_open(device);

    if (rc != HANTEK_OK)
        goto fail;

    rc = hantek_get_info(device, &info);

    if (rc != HANTEK_OK)
        goto fail;

    printf("Device: %s\n", info.name);
    printf("Serial: %s\n", info.serial);

    rc = hantek_config_default(&config);

    if (rc != HANTEK_OK)
        goto fail;

    /*
     * Calibration signal with a x10 probe.
     */

    config.channels[0].vdiv = HANTEK_VDIV_100MV;
    config.trigger.level = 153;

    config.channels[0].position = (uint8_t)position;

    printf("Vertical position: %lu\n", position);

    rc = hantek_configure(device, &config);

    if (rc != HANTEK_OK)
        goto fail;

    rc = hantek_capture(
        device,
        waveform,
        sizeof(waveform),
        2000,
        &frame);

    if (rc != HANTEK_OK)
        goto fail;

    printf("Samples: %u\n",
           (unsigned)frame.sample_count);

    printf("Interval: %.3f ns\n",
           frame.sample_interval_ns);

    printf("Triggered: %s\n",
           frame.triggered ? "yes" : "no");

    printf("Data length: %zu bytes\n",
           frame.data_len);

    uint8_t min = 255;
    uint8_t max = 0;
    double sum = 0.0;
    double sum_sq = 0.0;

    for (uint32_t i = 0; i < frame.sample_count; i++) {

        uint8_t sample;

        rc = hantek_frame_get_sample(
            &frame, 0, i, &sample);

        if (rc != HANTEK_OK)
            goto fail;

        sum += sample;
        sum_sq += (double)sample * sample;

        if (sample < min)
            min = sample;

        if (sample > max)
            max = sample;
    }

    double mean = sum / frame.sample_count;

    double variance =
       sum_sq / frame.sample_count - mean * mean;

    double stddev = sqrt(fmax(variance, 0.0));

    printf("ADC mean: %.6f\n", mean);
    printf("ADC stddev: %.6f\n", stddev);

    printf("Zero code error: %+.6f counts\n",
          mean - frame.scaling[0].zero_code);

    printf("CH1: min=%u max=%u pp=%u\n",
             (unsigned)min,
             (unsigned)max,
             (unsigned)(max - min));

    double vmin = 0.0;
    double vmax = 0.0;

    for (uint32_t i = 0; i < frame.sample_count; i++) {

       double voltage;

       rc = hantek_frame_get_voltage(
             &frame, 0, i, &voltage);

       if (rc != HANTEK_OK)
          goto fail;

       if (i == 0 || voltage < vmin)
          vmin = voltage;

       if (i == 0 || voltage > vmax)
          vmax = voltage;
    }

    printf("Zero code: %.3f\n",
          frame.scaling[0].zero_code);

    printf("Volts per count: %.6f\n",
          frame.scaling[0].volts_per_count);

    printf("CH1 input: min=%.4f V max=%.4f V pp=%.4f V\n",
          vmin, vmax, vmax - vmin);

    printf("CH1 probe x10: pp=%.4f V\n",
          (vmax - vmin) * 10.0);

    hantek_destroy(device);

    return EXIT_SUCCESS;

fail:

    fprintf(stderr, "Error: %d\n", rc);

    hantek_destroy(device);

    return EXIT_FAILURE;
}
