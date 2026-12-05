
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hardware.h"
#include "transport_mock.h"
#include "hantek_error.h"

#define CHECK(condition)                           \
    do {                                           \
        if (!(condition)) {                        \
            fprintf(stderr,                        \
                    "%s:%d: CHECK failed: %s\n",    \
                    __FILE__, __LINE__,             \
                    #condition);                   \
            exit(EXIT_FAILURE);                    \
        }                                          \
    } while (0)


static void prepare_config(hantek_config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));

    for (unsigned i = 0;
         i < HANTEK_MAX_CHANNELS; i++) {

        cfg->channels[i].enabled = (i == 0);

        cfg->channels[i].vdiv =
            HANTEK_VDIV_100MV;

        cfg->channels[i].coupling =
            HANTEK_COUPLING_DC;

        cfg->channels[i].position = 128;

        cfg->channels[i].bandwidth_limit = false;
    }

    cfg->timebase = 15;
    cfg->buffer_len = HANTEK_BUFFER_LEN;

    cfg->trigger.source = 0;
    cfg->trigger.level = 153;
    cfg->trigger.sweep = HANTEK_TRIGGER_AUTO;
    cfg->trigger.slope = HANTEK_TRIGGER_RISING;
    cfg->trigger.horizontal_position_percent = 50.0;
}


static void prepare_calibration(
    hantek_calibration_t *cal,
    hantek_amp_calibration_t *amp)
{
    memset(cal, 0, sizeof(*cal));

    /* Synthetic calibration data. */

    for (unsigned i = 0;
         i < HANTEK_CAL_WORDS - 1;
         i += 2) {

        cal->words[i] = 10000;
        cal->words[i + 1] = 50000;
    }

    cal->words[HANTEK_CAL_WORDS - 1] =
        HANTEK_CAL_FLAG;

    hantek_amp_calibration_default(amp);
}


static void test_configure(void)
{
    transport_mock_t mock;
    hantek_protocol_t proto;
    hantek_config_t cfg;
    hantek_calibration_t cal;
    hantek_amp_calibration_t amp;

    transport_mock_init(&mock);

    prepare_config(&cfg);
    prepare_calibration(&cal, &amp);

    CHECK(hantek_protocol_init(
        &proto,
        transport_mock_get_transport(&mock)
    ) == HANTEK_OK);

    CHECK(hantek_config_validate(&cfg)
          == HANTEK_OK);

    CHECK(hantek_config_channel_mode(&cfg)
          == 4);

    CHECK(hantek_config_sample_interval_ns(&cfg)
          == 800.0);

    CHECK(hantek_hardware_configure(
        &proto,
        &cfg,
        &cal,
        &amp,
        100,
        0xE003
    ) == HANTEK_OK);

    static const uint8_t expected_commands[] = {
        0x08,

        0x08, 0x08, 0x08, 0x08, 0x08,

        0x0F,
        0x10,

        0x08, 0x08,

        0x08, 0x08, 0x08, 0x08, 0x08,

        0x12,

        0x00, 0x01, 0x02, 0x04,

        0x07,
        0x11,
        0x1E
    };

    size_t command_index = 0;

    for (size_t i = 0;
         i < mock.call_count; i++) {

        const mock_call_t *call =
            &mock.calls[i];

        if (call->type != MOCK_BULK_OUT)
            continue;

        CHECK(command_index <
              sizeof(expected_commands));

        CHECK(call->len > 0);

        CHECK(call->data[0] ==
              expected_commands[command_index]);

        printf("Command %2zu: ",
               command_index + 1);

        for (size_t j = 0; j < call->len; j++)
            printf("%02X ", call->data[j]);

        printf("\n");

        command_index++;
    }

    CHECK(command_index ==
          sizeof(expected_commands));

    CHECK(mock.call_count == 85);
    CHECK(mock.total_delay_ms == 124);

    printf("\nCommands: %zu\n", command_index);
    printf("Transport calls: %zu\n",
           mock.call_count);

    printf("Total delay: %llu ms\n",
           (unsigned long long)
           mock.total_delay_ms);

    printf("test_configure: PASS\n");
}


int main(void)
{
    test_configure();

    return EXIT_SUCCESS;
}

