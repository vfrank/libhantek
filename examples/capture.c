
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <math.h>

#include "transport_usb.h"
#include "protocol.h"
#include "calibration.h"
#include "hardware.h"
#include "config.h"
#include "acquisition.h"
#include "hantek_error.h"
#include "errno.h"


static uint8_t usb_buffer[HANTEK_USB_PACKET_SIZE];
static uint8_t waveform[HANTEK_MAX_FRAME_BYTES];


static void prepare_config(hantek_config_t *cfg, uint8_t mask, uint8_t timebase)
{
    *cfg = (hantek_config_t){
        .timebase = timebase,
        .buffer_len = HANTEK_BUFFER_LEN,

        .trigger = {
            .source = 0,
            .level = 153,
            .sweep = HANTEK_TRIGGER_AUTO,
            .slope = HANTEK_TRIGGER_RISING,
            .horizontal_position_percent = 50.0
        }
    };
    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        cfg->channels[ch] =
            (hantek_channel_config_t){
                .enabled = (mask & (1u << ch)) != 0,
                .vdiv = HANTEK_VDIV_100MV,
                .coupling = HANTEK_COUPLING_DC,
                .bandwidth_limit = false,
                .position = 128
            };
    }

    /* Select the first enabled channel
       as the trigger source. */
    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        if (cfg->channels[ch].enabled) {
            cfg->trigger.source = ch;
            break;
        }
    }
}


static int print_statistics(
    const hantek_frame_t *frame,
    unsigned channel)
{
    if (frame->sample_count == 0)
        return HANTEK_ERR_PROTOCOL;

    uint8_t min = UINT8_MAX;
    uint8_t max = 0;

    double sum = 0.0;
    double sum_sq = 0.0;

    for (uint32_t i = 0;
         i < frame->sample_count; i++) {

        uint8_t sample;

        int ret = hantek_frame_get_sample(
            frame, channel, i, &sample
        );

        if (ret < 0)
            return ret;

        if (sample < min)
            min = sample;

        if (sample > max)
            max = sample;

        sum += sample;
        sum_sq += (double)sample * sample;
    }

    double mean = sum / frame->sample_count;

    double variance =
        sum_sq / frame->sample_count
        - mean * mean;

    double stddev = sqrt(fmax(variance, 0.0));

    printf("\nCH%u statistics:\n", channel + 1);

    printf("  Minimum:    %u\n", min);
    printf("  Maximum:    %u\n", max);
    printf("  Peak-peak:  %u\n",
           (unsigned)(max - min));

    printf("  Mean:       %.3f\n", mean);
    printf("  Std.dev:    %.3f\n", stddev);

    return HANTEK_OK;
}


static int save_csv(
    const hantek_frame_t *frame,
    const char *filename)
{
    FILE *file = fopen(filename, "w");

    if (!file) {
        perror(filename);
        return -1;
    }

    fprintf(file, "time_ns");

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        if (frame->channel_mask & (1u << ch))
            fprintf(file, ",ch%u_raw", ch + 1);
    }

    fprintf(file, "\n");

    for (uint32_t i = 0;
         i < frame->sample_count; i++) {

        double time_ns =
            i * frame->sample_interval_ns;

        fprintf(file, "%.3f", time_ns);

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS; ch++) {

            if (!(frame->channel_mask & (1u << ch)))
                continue;

            uint8_t sample;

            int ret = hantek_frame_get_sample(
                frame, ch, i, &sample
            );

            if (ret < 0) {
                fclose(file);
                return ret;
            }

            fprintf(file, ",%u", sample);
        }

        fprintf(file, "\n");
    }

    if (ferror(file)) {
        fclose(file);
        return -1;
    }

    if (fclose(file) != 0)
        return -1;

    printf("\nWaveform saved to %s\n", filename);

    return HANTEK_OK;
}


int main(int argc, char *argv[])
{
    uint8_t mask = 0x01;

    if (argc > 3) {
        fprintf(stderr,
                "Usage: %s [channel_mask]\n",
                argv[0]);

        return EXIT_FAILURE;
    }

    if (argc >= 2) {

        char *end;

        errno = 0;

        unsigned long value =
            strtoul(argv[1], &end, 0);

        if (errno != 0 ||
            end == argv[1] ||
            *end != '\0' ||
            value == 0 ||
            value > 0x0F) {

            fprintf(stderr,
                    "Invalid channel mask: %s\n",
                    argv[1]);

            return EXIT_FAILURE;
        }

        mask = (uint8_t)value;
    }

    printf("Requested channel mask: 0x%02X\n",
           mask);

    uint8_t timebase = 15;

    if (argc >= 3) {
       char *end;

       errno = 0;

       unsigned long value =
          strtoul(argv[2], &end, 0);

       if (errno != 0 ||
             end == argv[2] ||
             *end != '\0' ||
             value >= HANTEK_TIMEBASE_COUNT) {
          fprintf(stderr, "Invalid timebase index\n");
          return EXIT_FAILURE;
       }

       timebase = (uint8_t)value;
    }

    printf("Timebase index: %u\n",
          (unsigned)timebase);    transport_usb_t usb;

    hantek_protocol_t proto;

    hantek_device_info_t info;
    hantek_calibration_t cal;
    hantek_amp_calibration_t amp;

    hantek_config_t cfg;
    hantek_frame_t frame;

    uint16_t fpga_version;

    int ret = transport_usb_open(
        &usb,
        usb_buffer,
        sizeof(usb_buffer)
    );

    if (ret < 0) {
        fprintf(stderr,
                "USB open failed: %d\n", ret);

        return EXIT_FAILURE;
    }

    printf("USB device opened\n");

    ret = hantek_protocol_init(
        &proto,
        transport_usb_get_transport(&usb)
    );

    if (ret < 0)
        goto cleanup;

    ret = hantek_protocol_reset(
        &proto,
        &fpga_version
    );

    if (ret < 0)
        goto cleanup;

    printf("FPGA version: 0x%04X\n",
           fpga_version);

    ret = hantek_protocol_read_info(
        &proto, &info
    );

    if (ret < 0)
        goto cleanup;

    printf("Device: %s\n", info.name);
    printf("PCB: %s\n", info.pcb_version);

    ret = hantek_calibration_read(
        &proto, &cal
    );

    if (ret < 0)
        goto cleanup;

    ret = hantek_amp_calibration_read(
        &proto, &amp
    );

    if (ret == HANTEK_ERR_BAD_CALIBRATION) {

        printf("Invalid amplitude calibration, "
               "using unity trims\n");

        hantek_amp_calibration_default(&amp);

    } else if (ret < 0) {

        goto cleanup;
    }

    ret = hantek_hardware_init(&proto);

    if (ret < 0)
        goto cleanup;

    printf("Hardware initialized\n");

    prepare_config(&cfg, mask, timebase);

    ret = hantek_hardware_configure(
        &proto,
        &cfg,
        &cal,
        &amp,
        info.pcb_revision,
        fpga_version
    );

    if (ret < 0)
        goto cleanup;

    printf("Hardware configured\n");

    printf("\nStarting acquisition...\n");

    ret = hantek_acquisition_capture(
        &proto,
        &cfg,
        NULL,
        waveform,
        sizeof(waveform),
        2000,
        &frame
    );

    if (ret < 0)
        goto cleanup;

    printf("Acquisition successful\n");

    printf("\nFrame information:\n");

    printf("  State:           0x%04X\n",
           frame.state);

    printf("  Triggered:       %s\n",
           frame.triggered ? "yes" : "no");

    printf("  Channel mask:    0x%02X\n",
           frame.channel_mask);

    printf("  Stride:          %u\n",
           frame.stride);

    printf("  Received bytes:  %zu\n",
           frame.data_len);

    printf("  Valid samples:   %u\n",
           frame.sample_count);

    printf("  Skipped samples: %u\n",
           frame.skip_samples);

    printf("  Sample interval: %.3f ns\n",
           frame.sample_interval_ns);

    printf("  Trigger address: 0x%04X\n",
           frame.trigger_address);

    printf("  End address:     0x%04X\n",
           frame.end_address);

    printf("  Start address:   0x%04X\n",
           frame.start_address);

    if (frame.triggered)
        printf("  Trigger sample:  %u\n",
               frame.trigger_sample);

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        if (!(frame.channel_mask & (1u << ch)))
            continue;

        ret = print_statistics(&frame, ch);

        if (ret < 0)
            goto cleanup;
    }

    ret = save_csv(&frame, "capture.csv");


cleanup:

    if (ret < 0)
        fprintf(stderr,
                "\nOperation failed: %d\n", ret);

    transport_usb_close(&usb);

    printf("USB device closed\n");

    return ret < 0
        ? EXIT_FAILURE
        : EXIT_SUCCESS;
}

