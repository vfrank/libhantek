#include <stdio.h>
#include <stdint.h>

#include "transport_usb.h"
#include "protocol.h"
#include "hardware.h"
#include "calibration.h"
#include "hantek_error.h"
#include "config.h"

int main(void)
{
    transport_usb_t usb;
    hantek_protocol_t proto;

    uint8_t scratch[512];
    uint16_t fpga_version = 0;

    hantek_device_info_t info;
    hantek_calibration_t cal;
    hantek_amp_calibration_t amp;
    uint16_t state;

    int ret = transport_usb_open(
        &usb,
        scratch,
        sizeof(scratch)
    );

    hantek_config_t cfg = {
       .timebase = 15,
       .buffer_len = HANTEK_BUFFER_LEN,

       .trigger = {
          .source = 0,
          .level = 153,
          .sweep = HANTEK_TRIGGER_AUTO,
          .slope = HANTEK_TRIGGER_RISING,
          .horizontal_position_percent = 50.0
       }
    };


    if (ret < 0) {
        fprintf(stderr, "USB open failed: %d\n", ret);
        return 1;
    }

    printf("USB device opened\n");

    ret = hantek_protocol_init(
        &proto,
        transport_usb_get_transport(&usb)
    );

    if (ret < 0) {
        fprintf(stderr, "Protocol init failed: %d\n", ret);
        goto cleanup;
    }

    printf("Protocol initialized\n");

    ret = hantek_protocol_reset(
        &proto,
        &fpga_version
    );

    if (ret < 0) {
        fprintf(stderr, "Reset failed: %d\n", ret);
        goto cleanup;
    }

    printf("Reset successful\n");

    printf("Packet size: %zu bytes\n",
           proto.packet_size);

    printf("FPGA version: 0x%04X\n",
           (unsigned)fpga_version);

    ret = hantek_protocol_read_info(
        &proto,
        &info
    );

    if (ret < 0) {
        fprintf(stderr, "Info read failed: %d\n", ret);
        goto cleanup;
    }

    printf("Device name: %s\n", info.name);
    printf("PCB version: %s\n", info.pcb_version);
    printf("PCB revision: %u\n",
           (unsigned)info.pcb_revision);
    printf("Serial number: %s\n", info.serial);

    printf("Raw info (%zu bytes):\n", info.raw_len);

    for (size_t i = 0; i < info.raw_len; i++) {

        if (i % 16 == 0)
            printf("%04zX: ", i);

        printf("%02X ", (unsigned)info.raw[i]);

        if (i % 16 == 15 || i + 1 == info.raw_len)
            printf("\n");
    }

    char version[HANTEK_DRIVER_VERSION_LEN];

    ret = hantek_protocol_read_driver_version(
        &proto,
        version
    );

    if (ret < 0) {
        fprintf(stderr,
                "Driver version read failed: %d\n", ret);
    } else {
        printf("Driver version: %s\n", version);
    }

    ret = hantek_calibration_read(&proto, &cal);

    if (ret < 0) {
        fprintf(stderr,
                "Factory calibration failed: %d\n",
                ret);
        goto cleanup;
    }

    printf("Factory calibration: valid\n");

    printf("Factory calibration flag: 0x%04X\n",
           (unsigned)cal.words[HANTEK_CAL_WORDS - 1]);


    ret = hantek_amp_calibration_read(&proto, &amp);

    if (ret == HANTEK_ERR_BAD_CALIBRATION ||
        ret == HANTEK_ERR_PROTOCOL) {

        printf("Amplitude calibration: "
               "using default values\n");

    } else if (ret < 0) {

        fprintf(stderr,
                "Amplitude calibration failed: %d\n",
                ret);
        goto cleanup;

    } else {

        printf("Amplitude calibration: valid\n");
    }

    printf("Amplitude calibration flag: 0x%04X\n",
           (unsigned)amp.words[HANTEK_AMP_WORDS]);


    unsigned corrected = 0;

    for (size_t i = 0; i < HANTEK_AMP_WORDS; i++) {

        if (amp.words[i] != HANTEK_AMP_UNITY)
            corrected++;
    }

    printf("Non-unity amplitude words: %u\n",
           corrected);


    printf("\nCalibration test, 100 mV/div:\n");

    printf("CH  Mode   Pos=0  Pos=128  Pos=255  Trim\n");

    static const uint8_t modes[] = {1, 2, 4};

    for (unsigned ch = 0; ch < 4; ch++) {

        for (size_t i = 0; i < sizeof(modes); i++) {

            uint8_t k = modes[i];

            uint16_t p0, p128, p255, trim;

            ret = hantek_calibration_position_word(
                &cal, ch, 5, k, 0, &p0);
            if (ret < 0)
                goto cleanup;

            ret = hantek_calibration_position_word(
                &cal, ch, 5, k, 128, &p128);
            if (ret < 0)
                goto cleanup;

            ret = hantek_calibration_position_word(
                &cal, ch, 5, k, 255, &p255);
            if (ret < 0)
                goto cleanup;

            ret = hantek_amp_calibration_trim(
                &amp, ch, 5, k, &trim);
            if (ret < 0)
                goto cleanup;

            printf("%2u  %4u   %5u  %7u  %7u  0x%04X\n",
                   ch + 1,
                   (unsigned)k,
                   (unsigned)p0,
                   (unsigned)p128,
                   (unsigned)p255,
                   (unsigned)trim);
        }
    }

    printf("\n");

    ret = hantek_protocol_get_state(
        &proto,
        &state
    );

    if (ret < 0) {
        fprintf(stderr, "State read failed: %d\n", ret);
        goto cleanup;
    }

    printf("State before hardware init: 0x%04X\n",
          (unsigned)state);

    printf("Triggered: %s\n",
        state & HANTEK_STATE_TRIGGERED
        ? "yes" : "no");

    printf("Data ready: %s\n",
        state & HANTEK_STATE_DATA_READY
        ? "yes" : "no");

    uint16_t state_before = state;

    printf("\nInitializing hardware...\n");

    ret = hantek_hardware_init(&proto);

    if (ret < 0) {
        fprintf(stderr,
                "Hardware init failed: %d\n",
                ret);
        goto cleanup;
    }

    printf("Hardware initialization successful\n");


    for (unsigned i = 0;
          i < HANTEK_MAX_CHANNELS; i++) {

       cfg.channels[i] = (hantek_channel_config_t){
          .enabled = (i == 0),
          .vdiv = HANTEK_VDIV_100MV,
          .coupling = HANTEK_COUPLING_DC,
          .bandwidth_limit = false,
          .position = 128
       };
    }

    printf("\nConfiguring oscilloscope...\n");

    printf("Channel mask: 0x%02X\n",
          hantek_config_channel_mask(&cfg));

    printf("ADC mode: %u\n",
          hantek_config_channel_mode(&cfg));

    printf("Timebase: %.0f ns/div\n",
          hantek_timebase_ns_per_div(cfg.timebase));

    printf("Sample interval: %.1f ns\n",
          hantek_config_sample_interval_ns(&cfg));

    ret = hantek_hardware_configure(
          &proto,
          &cfg,
          &cal,
          &amp,
          info.pcb_revision,
          fpga_version
          );

    if (ret < 0) {
       printf("Configuration failed: %d\n", ret);
       goto cleanup;
    }

    printf("Configuration successful\n");

    ret = hantek_protocol_get_state(
          &proto,
          &state
          );

    if (ret < 0) {
       printf("State read failed: %d\n", ret);
       goto cleanup;
    }

    printf("State after configuration: 0x%04X\n",
          state);

    printf("Triggered: %s\n",
          (state & HANTEK_STATE_TRIGGERED)
          ? "yes" : "no");

    printf("Data ready: %s\n",
          (state & HANTEK_STATE_DATA_READY)
          ? "yes" : "no");


    ret = hantek_protocol_get_state(
          &proto,
          &state
          );

    if (ret < 0) {
       fprintf(stderr,
             "State read failed: %d\n",
             ret);
       goto cleanup;
    }

    printf("State after hardware init: 0x%04X\n",
           (unsigned)state);

    printf("Changed state bits: 0x%04X\n",
           (unsigned)(state_before ^ state));

    printf("Triggered: %s\n",
           state & HANTEK_STATE_TRIGGERED
           ? "yes" : "no");

    printf("Data ready: %s\n",
           state & HANTEK_STATE_DATA_READY
           ? "yes" : "no");
cleanup:

    transport_usb_close(&usb);

    printf("USB device closed\n");

    return ret < 0 ? 1 : 0;
}

