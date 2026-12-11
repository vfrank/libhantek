#include <stdio.h>
#include <stdlib.h>

#include "hantek.h"


static uint8_t waveform[HANTEK_MAX_FRAME_BYTES];


int main(void)
{
    hantek_device_t *device = NULL;

    hantek_config_t config;
    hantek_device_info_t info;
    hantek_frame_t frame;

    int rc;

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

    for (uint32_t i = 0; i < frame.sample_count; i++) {

        uint8_t sample;

        rc = hantek_frame_get_sample(
            &frame, 0, i, &sample);

        if (rc != HANTEK_OK)
            goto fail;

        if (sample < min)
            min = sample;

        if (sample > max)
            max = sample;
    }

    printf("CH1: min=%u max=%u pp=%u\n",
           (unsigned)min,
           (unsigned)max,
           (unsigned)(max - min));

    hantek_destroy(device);

    return EXIT_SUCCESS;

fail:

    fprintf(stderr, "Error: %d\n", rc);

    hantek_destroy(device);

    return EXIT_FAILURE;
}
