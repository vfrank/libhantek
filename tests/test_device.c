#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>

#include "hantek.h"
#include "hantek_internal.h"
#include "device_fixture.h"

#define CHECK(expr)                                      \
    do {                                                 \
        if (!(expr)) {                                   \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", \
                    __FILE__, __LINE__, #expr);           \
            exit(EXIT_FAILURE);                          \
        }                                                \
    } while (0)

static void check_state(
    const hantek_device_t *device,
    hantek_device_state_t expected)
{
    hantek_device_state_t actual;

    CHECK(hantek_get_state(device, &actual)
          == HANTEK_OK);

    CHECK(actual == expected);
}


static hantek_device_t *open_mock_device(
    device_fixture_t *fixture)
{
    hantek_device_t *device = NULL;

    CHECK(hantek_create(&device)
          == HANTEK_OK);

    CHECK(device_fixture_init(fixture)
          == HANTEK_OK);

    CHECK(device_fixture_open(fixture, device)
          == HANTEK_OK);

    check_state(device, HANTEK_DEVICE_OPEN);

    return device;
}

static hantek_device_t *open_configured_device(
    device_fixture_t *fixture)
{
    hantek_device_t *device =
        open_mock_device(fixture);

    hantek_config_t config;

    CHECK(hantek_config_default(&config)
          == HANTEK_OK);

    config.trigger.sweep =
        HANTEK_TRIGGER_NORMAL;

    CHECK(hantek_configure(device, &config)
          == HANTEK_OK);

    check_state(
        device,
        HANTEK_DEVICE_CONFIGURED);

    transport_mock_reset_trace(
        &fixture->mock);

    return device;
}

static void queue_timeout_responses(
    device_fixture_t *fixture)
{
    static const uint8_t response[
        HANTEK_PACKET_HS] = {
            0x00, 0xC4
        };

    for (unsigned i = 0; i < 6; i++) {

        CHECK(transport_mock_queue_response(
            &fixture->mock,
            response,
            sizeof(response))
            == HANTEK_OK);
    }
}

static size_t find_stop_call(
    const transport_mock_t *mock)
{
    for (size_t i = 0;
         i < mock->call_count;
         i++) {

        const mock_call_t *call =
            &mock->calls[i];

        if (call->type == MOCK_BULK_OUT &&
            call->len == 4 &&
            call->data[0] == 0x03 &&
            call->data[1] == 0x00 &&
            call->data[2] == 0x04 &&
            call->data[3] == 0x00) {

            return i;
        }
    }

    return SIZE_MAX;
}

static void read_all_zero_corrections(
    hantek_device_t *device,
    double corrections[HANTEK_MAX_CHANNELS]
                      [HANTEK_VDIV_COUNT])
{
    hantek_config_t saved;
    hantek_config_t config;

    CHECK(hantek_get_config(device, &saved)
          == HANTEK_OK);

    CHECK(hantek_config_default(&config)
          == HANTEK_OK);

    config.timebase = 15;

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS;
         ch++) {

        config.channels[ch].enabled = true;
    }

    for (unsigned v = 0;
         v < HANTEK_VDIV_COUNT;
         v++) {

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS;
             ch++) {

            config.channels[ch].vdiv =
                (hantek_vdiv_t)v;
        }

        CHECK(hantek_configure(device, &config)
              == HANTEK_OK);

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS;
             ch++) {

            CHECK(hantek_zero_get(
                device,
                ch,
                &corrections[ch][v])
                == HANTEK_OK);
        }
    }

    CHECK(hantek_configure(device, &saved)
          == HANTEK_OK);
}

static size_t find_restore_call(
    const transport_mock_t *mock)
{
    /*
     * Find the last waveform read.
     * Configuration restoration begins
     * immediately after it.
     */

    for (size_t i = mock->call_count;
         i > 0;
         i--) {

        const mock_call_t *call =
            &transport_mock_trace(mock)[i - 1];

        if (call->type == MOCK_BULK_IN) {

            if (call->len ==
                HANTEK_MAX_FRAME_BYTES) {

                if (i < mock->call_count)
                    return i;

                return SIZE_MAX;
            }
        }
    }

    return SIZE_MAX;
}

static void test_mock_capture_timeout(void)
{
    static device_fixture_t fixture;
    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];

    hantek_device_t *device =
        open_configured_device(&fixture);

    hantek_frame_t frame;
    hantek_config_t config;

    queue_timeout_responses(&fixture);

    CHECK(hantek_capture(
        device,
        buffer,
        sizeof(buffer),
        100,
        &frame)
        == HANTEK_ERR_TIMEOUT);

    check_state(
        device,
        HANTEK_DEVICE_CONFIGURED);

    CHECK(frame.data == NULL);
    CHECK(frame.data_len == 0);
    CHECK(frame.sample_count == 0);

    CHECK(hantek_get_config(device, &config)
          == HANTEK_OK);

    hantek_destroy(device);

    puts("test_mock_capture_timeout: PASS");
}

static void test_mock_capture_stop_failure(void)
{
    static device_fixture_t fixture;
    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];

    size_t stop_call = SIZE_MAX;

    for (unsigned pass = 0; pass < 2; pass++) {

        hantek_device_t *device =
            open_configured_device(&fixture);

        hantek_frame_t frame;
        hantek_config_t config;

        queue_timeout_responses(&fixture);

        if (pass == 1) {

            transport_mock_set_failure(
                &fixture.mock,
                stop_call,
                -4);
        }

        CHECK(hantek_capture(
            device,
            buffer,
            sizeof(buffer),
            100,
            &frame)
            == HANTEK_ERR_TIMEOUT);

        CHECK(frame.data == NULL);
        CHECK(frame.sample_count == 0);

        if (pass == 0) {

            check_state(
                device,
                HANTEK_DEVICE_CONFIGURED);

            stop_call =
                find_stop_call(&fixture.mock);

            CHECK(stop_call != SIZE_MAX);

        } else {

            check_state(
                device,
                HANTEK_DEVICE_ERROR);

            CHECK(hantek_get_config(
                device, &config)
                == HANTEK_ERR_INVALID_STATE);

            size_t calls =
                fixture.mock.call_count;

            CHECK(hantek_capture(
                device,
                buffer,
                sizeof(buffer),
                100,
                &frame)
                == HANTEK_ERR_INVALID_STATE);

            CHECK(fixture.mock.call_count
                  == calls);
        }

        hantek_close(device);

        check_state(
            device,
            HANTEK_DEVICE_CLOSED);

        hantek_destroy(device);
    }

    puts("test_mock_capture_stop_failure: PASS");
}

static void test_mock_capture_communication_failure(void)
{
    static device_fixture_t fixture;
    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];

    hantek_device_t *device =
        open_configured_device(&fixture);

    hantek_frame_t frame;

    /*
     * Allow START to complete.
     * Fail the first state-query operation.
     */

    transport_mock_set_failure(
        &fixture.mock,
        3,
        -4);

    CHECK(hantek_capture(
        device,
        buffer,
        sizeof(buffer),
        100,
        &frame)
        == -4);

    check_state(
        device,
        HANTEK_DEVICE_ERROR);

    CHECK(frame.data == NULL);
    CHECK(frame.sample_count == 0);

    CHECK(find_stop_call(&fixture.mock)
          != SIZE_MAX);

    hantek_close(device);

    check_state(
        device,
        HANTEK_DEVICE_CLOSED);

    hantek_destroy(device);

    puts("test_mock_capture_communication_failure: PASS");
}

static void test_mock_configure(void)
{
    static device_fixture_t fixture;

    hantek_device_t *device =
        open_mock_device(&fixture);

    hantek_config_t config;
    hantek_config_t actual;

    CHECK(hantek_config_default(&config)
          == HANTEK_OK);

    config.channels[0].vdiv =
        HANTEK_VDIV_100MV;

    CHECK(hantek_configure(device, &config)
          == HANTEK_OK);

    check_state(device, HANTEK_DEVICE_CONFIGURED);

    CHECK(hantek_get_config(device, &actual)
          == HANTEK_OK);

    CHECK(actual.channels[0].vdiv ==
          HANTEK_VDIV_100MV);

    CHECK(actual.timebase == config.timebase);

    CHECK(actual.trigger.source ==
          config.trigger.source);

    hantek_close(device);

    check_state(device, HANTEK_DEVICE_CLOSED);

    hantek_destroy(device);

    puts("test_mock_configure: PASS");
}

static void test_mock_invalid_config(void)
{
    static device_fixture_t fixture;

    hantek_device_t *device =
        open_mock_device(&fixture);

    hantek_config_t config;
    hantek_config_t actual;

    CHECK(hantek_config_default(&config)
          == HANTEK_OK);

    CHECK(hantek_configure(device, &config)
          == HANTEK_OK);

    check_state(device, HANTEK_DEVICE_CONFIGURED);

    size_t calls = fixture.mock.call_count;

    /* Disable the only enabled channel. */

    config.channels[0].enabled = false;

    CHECK(hantek_configure(device, &config)
          == HANTEK_ERR_INVALID_PARAMETER);

    /* No hardware operations are allowed. */

    CHECK(fixture.mock.call_count == calls);

    check_state(device, HANTEK_DEVICE_CONFIGURED);

    /* Previous configuration must remain valid. */

    CHECK(hantek_get_config(device, &actual)
          == HANTEK_OK);

    CHECK(actual.channels[0].enabled);

    hantek_destroy(device);

    puts("test_mock_invalid_config: PASS");
}

static void test_mock_configure_failure(void)
{
    static device_fixture_t fixture;
    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];

    hantek_device_t *device =
        open_mock_device(&fixture);

    hantek_config_t config;
    hantek_config_t actual;
    hantek_frame_t frame;
    hantek_device_info_t info;

    const int transport_error = -4;

    CHECK(hantek_config_default(&config)
          == HANTEK_OK);

    size_t calls = fixture.mock.call_count;

    /*
     * Allow the first hardware command to
     * complete, then inject a failure.
     */

    transport_mock_set_failure(
        &fixture.mock,
        calls + 3,
        transport_error);

    CHECK(hantek_configure(device, &config)
          == transport_error);

    check_state(device, HANTEK_DEVICE_ERROR);

    /*
     * Hardware-dependent operations must
     * now be rejected.
     */

    calls = fixture.mock.call_count;

    CHECK(hantek_configure(device, &config)
          == HANTEK_ERR_INVALID_STATE);

    CHECK(hantek_get_config(device, &actual)
          == HANTEK_ERR_INVALID_STATE);

    CHECK(hantek_capture(
        device,
        buffer,
        sizeof(buffer),
        100,
        &frame)
        == HANTEK_ERR_INVALID_STATE);

    CHECK(frame.data == NULL);

    CHECK(device_fixture_open(&fixture, device)
          == HANTEK_ERR_INVALID_STATE);

    /* Cached information remains available. */

    CHECK(hantek_get_info(device, &info)
          == HANTEK_OK);

    CHECK(strcmp(info.serial, "TEST0001") == 0);

    /* Rejected operations must not use transport. */

    CHECK(fixture.mock.call_count == calls);

    /* Explicit recovery. */

    hantek_close(device);

    check_state(device, HANTEK_DEVICE_CLOSED);

    CHECK(device_fixture_init(&fixture)
          == HANTEK_OK);

    CHECK(device_fixture_open(&fixture, device)
          == HANTEK_OK);

    check_state(device, HANTEK_DEVICE_OPEN);

    CHECK(hantek_configure(device, &config)
          == HANTEK_OK);

    check_state(device, HANTEK_DEVICE_CONFIGURED);

    hantek_destroy(device);

    puts("test_mock_configure_failure: PASS");
}

static void test_mock_capture_small_buffer(void)
{
    static device_fixture_t fixture;

    uint8_t buffer[16];

    hantek_device_t *device =
        open_mock_device(&fixture);

    hantek_config_t config;
    hantek_frame_t frame;

    CHECK(hantek_config_default(&config)
          == HANTEK_OK);

    CHECK(hantek_configure(device, &config)
          == HANTEK_OK);

    size_t calls = fixture.mock.call_count;

    CHECK(hantek_capture(
        device,
        buffer,
        sizeof(buffer),
        100,
        &frame)
        == HANTEK_ERR_BUFFER_TOO_SMALL);

    check_state(device, HANTEK_DEVICE_CONFIGURED);

    CHECK(fixture.mock.call_count == calls);

    CHECK(frame.data == NULL);
    CHECK(frame.data_len == 0);
    CHECK(frame.sample_count == 0);

    hantek_destroy(device);

    puts("test_mock_capture_small_buffer: PASS");
}

static void test_create_destroy(void)
{
    hantek_device_t *device = NULL;

    CHECK(hantek_create(&device) == HANTEK_OK);
    CHECK(device != NULL);

    hantek_destroy(device);

    printf("test_create_destroy: PASS\n");
}


static void test_create_invalid_parameter(void)
{
    CHECK(hantek_create(NULL) ==
          HANTEK_ERR_INVALID_PARAMETER);

    printf("test_create_invalid_parameter: PASS\n");
}


static void test_destroy_null(void)
{
    hantek_destroy(NULL);

    printf("test_destroy_null: PASS\n");
}


static void test_multiple_instances(void)
{
    hantek_device_t *first = NULL;
    hantek_device_t *second = NULL;

    CHECK(hantek_create(&first) == HANTEK_OK);
    CHECK(hantek_create(&second) == HANTEK_OK);

    CHECK(first != NULL);
    CHECK(second != NULL);

    CHECK(first != second);

    hantek_destroy(first);
    hantek_destroy(second);

    printf("test_multiple_instances: PASS\n");
}

static void test_open_null(void)
{
    CHECK(hantek_open(NULL) ==
          HANTEK_ERR_INVALID_PARAMETER);

    printf("test_open_null: PASS\n");
}


static void test_close_null(void)
{
    hantek_close(NULL);

    printf("test_close_null: PASS\n");
}


static void test_close_closed_device(void)
{
    hantek_device_t *device = NULL;

    CHECK(hantek_create(&device) == HANTEK_OK);

    hantek_close(device);
    hantek_close(device);

    hantek_destroy(device);

    printf("test_close_closed_device: PASS\n");
}

static void test_closed_device_operations(void)
{
    hantek_device_t *device = NULL;

    hantek_device_info_t info;
    hantek_config_t config = {0};

    CHECK(hantek_create(&device) == HANTEK_OK);

    CHECK(hantek_get_info(device, &info) ==
          HANTEK_ERR_INVALID_STATE);

    CHECK(hantek_configure(device, &config) ==
          HANTEK_ERR_INVALID_STATE);

    CHECK(hantek_get_config(device, &config) ==
          HANTEK_ERR_INVALID_STATE);

    hantek_destroy(device);

    printf("test_closed_device_operations: PASS\n");
}


static void test_invalid_parameters(void)
{
    hantek_device_t *device = NULL;

    hantek_device_info_t info;
    hantek_config_t config = {0};

    CHECK(hantek_create(&device) == HANTEK_OK);

    CHECK(hantek_get_info(NULL, &info) ==
          HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_get_info(device, NULL) ==
          HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_configure(NULL, &config) ==
          HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_configure(device, NULL) ==
          HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_get_config(NULL, &config) ==
          HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_get_config(device, NULL) ==
          HANTEK_ERR_INVALID_PARAMETER);

    hantek_destroy(device);

    printf("test_invalid_parameters: PASS\n");
}

static void test_default_config(void)
{
    hantek_config_t config;

    CHECK(hantek_config_default(&config) ==
          HANTEK_OK);

    CHECK(config.buffer_len == HANTEK_BUFFER_LEN);
    CHECK(config.timebase == 15);

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS;
         ch++) {

        CHECK(config.channels[ch].enabled ==
              (ch == 0));

        CHECK(config.channels[ch].vdiv ==
              HANTEK_VDIV_1V);

        CHECK(config.channels[ch].coupling ==
              HANTEK_COUPLING_DC);

        CHECK(!config.channels[ch].bandwidth_limit);

        CHECK(config.channels[ch].position == 128);
    }

    CHECK(config.trigger.source == 0);
    CHECK(config.trigger.level == 128);

    CHECK(config.trigger.sweep ==
          HANTEK_TRIGGER_AUTO);

    CHECK(config.trigger.slope ==
          HANTEK_TRIGGER_RISING);

    CHECK(config.trigger.horizontal_position_percent
          == 50.0);

    CHECK(hantek_config_default(NULL) ==
          HANTEK_ERR_INVALID_PARAMETER);

    printf("test_default_config: PASS\n");
}

static void test_capture_closed_device(void)
{
    hantek_device_t *device = NULL;

    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];

    hantek_frame_t frame = {
        .data = buffer,
        .data_len = sizeof(buffer),
        .sample_count = 4096
    };

    CHECK(hantek_create(&device) == HANTEK_OK);

    CHECK(hantek_capture(
        device,
        buffer,
        sizeof(buffer),
        2000,
        &frame) == HANTEK_ERR_INVALID_STATE);

    CHECK(frame.data == NULL);
    CHECK(frame.data_len == 0);
    CHECK(frame.sample_count == 0);

    hantek_destroy(device);

    printf("test_capture_closed_device: PASS\n");
}

static void test_capture_invalid_parameters(void)
{
    hantek_device_t *device = NULL;

    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];

    hantek_frame_t frame;

    CHECK(hantek_create(&device) == HANTEK_OK);

    CHECK(hantek_capture(
        NULL, buffer, sizeof(buffer), 2000, &frame)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_capture(
        device, NULL, sizeof(buffer), 2000, &frame)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_capture(
        device, buffer, sizeof(buffer), 0, &frame)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_capture(
        device, buffer, sizeof(buffer), 2000, NULL)
        == HANTEK_ERR_INVALID_PARAMETER);

    hantek_destroy(device);

    printf("test_capture_invalid_parameters: PASS\n");
}

static void test_zero_invalid_parameters(void)
{
    hantek_device_t *device = NULL;

    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];

    double correction;

    CHECK(hantek_create(&device) == HANTEK_OK);

    /* Calibrate */

    CHECK(hantek_zero_calibrate(
        NULL, 0, buffer, sizeof(buffer), 2000)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_calibrate(
        device, HANTEK_MAX_CHANNELS,
        buffer, sizeof(buffer), 2000)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_calibrate(
        device, 0, NULL, sizeof(buffer), 2000)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_calibrate(
        device, 0, buffer, sizeof(buffer), 0)
        == HANTEK_ERR_INVALID_PARAMETER);

    /* Clear */

    CHECK(hantek_zero_clear(NULL, 0)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_clear(
        device, HANTEK_MAX_CHANNELS)
        == HANTEK_ERR_INVALID_PARAMETER);

    /* Get */

    CHECK(hantek_zero_get(NULL, 0, &correction)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_get(device, 0, NULL)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_get(
        device, HANTEK_MAX_CHANNELS, &correction)
        == HANTEK_ERR_INVALID_PARAMETER);

    hantek_destroy(device);

    printf("test_zero_invalid_parameters: PASS\n");
}

static void test_zero_closed_device(void)
{
    hantek_device_t *device = NULL;

    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];

    double correction;

    CHECK(hantek_create(&device) == HANTEK_OK);

    CHECK(hantek_zero_calibrate(
        device, 0, buffer, sizeof(buffer), 2000)
        == HANTEK_ERR_INVALID_STATE);

    CHECK(hantek_zero_clear(device, 0)
        == HANTEK_ERR_INVALID_STATE);

    CHECK(hantek_zero_get(device, 0, &correction)
        == HANTEK_ERR_INVALID_STATE);

    hantek_destroy(device);

    printf("test_zero_closed_device: PASS\n");
}

static void test_initial_state(void)
{
    hantek_device_t *device = NULL;
    hantek_device_state_t state;

    CHECK(hantek_create(&device) == HANTEK_OK);

    CHECK(hantek_get_state(device, &state)
          == HANTEK_OK);

    CHECK(state == HANTEK_DEVICE_CLOSED);

    hantek_close(device);

    CHECK(hantek_get_state(device, &state)
          == HANTEK_OK);

    CHECK(state == HANTEK_DEVICE_CLOSED);

    hantek_destroy(device);

    puts("test_initial_state: PASS");
}


static void test_invalid_transport(void)
{
    hantek_device_t *device = NULL;
    hantek_device_state_t state;

    transport_t transport = {0};

    CHECK(hantek_create(&device) == HANTEK_OK);

    CHECK(hantek_open_with_transport(
        NULL, transport)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_open_with_transport(
        device, transport)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_get_state(device, &state)
          == HANTEK_OK);

    CHECK(state == HANTEK_DEVICE_CLOSED);

    CHECK(hantek_get_state(NULL, &state)
          == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_get_state(device, NULL)
          == HANTEK_ERR_INVALID_PARAMETER);

    hantek_destroy(device);

    puts("test_invalid_transport: PASS");
}

static void test_mock_device_lifecycle(void)
{
    static device_fixture_t fixture;

    hantek_device_t *device = NULL;

    hantek_device_state_t state;
    hantek_device_info_t info;
    hantek_config_t config;

    CHECK(hantek_create(&device)
          == HANTEK_OK);

    CHECK(device_fixture_init(&fixture)
          == HANTEK_OK);

    CHECK(device_fixture_open(&fixture, device)
          == HANTEK_OK);

    /* Verify OPEN state. */

    CHECK(hantek_get_state(device, &state)
          == HANTEK_OK);

    CHECK(state == HANTEK_DEVICE_OPEN);

    /* Verify device identification. */

    CHECK(hantek_get_info(device, &info)
          == HANTEK_OK);

    CHECK(strcmp(info.name, "6000") == 0);

    CHECK(strcmp(info.pcb_version, "V1.00")
          == 0);

    CHECK(strcmp(info.serial, "TEST0001")
          == 0);

    CHECK(info.pcb_revision == 100);

    CHECK(info.raw_len == HANTEK_INFO_LEN);

    /* Reset response must be consumed. */

    CHECK(fixture.mock.response_next == 1);

    /* Repeated open must be rejected. */

    size_t calls = fixture.mock.call_count;

    CHECK(device_fixture_open(&fixture, device)
          == HANTEK_ERR_INVALID_STATE);

    CHECK(fixture.mock.call_count == calls);

    /* Configuration is not yet available. */

    CHECK(hantek_get_config(device, &config)
          == HANTEK_ERR_INVALID_STATE);

    /* Close the device. */

    hantek_close(device);

    CHECK(hantek_get_state(device, &state)
          == HANTEK_OK);

    CHECK(state == HANTEK_DEVICE_CLOSED);

    CHECK(hantek_get_info(device, &info)
          == HANTEK_ERR_INVALID_STATE);

    /* Prepare a new simulated connection. */

    CHECK(device_fixture_init(&fixture)
          == HANTEK_OK);

    CHECK(device_fixture_open(&fixture, device)
          == HANTEK_OK);

    CHECK(hantek_get_state(device, &state)
          == HANTEK_OK);

    CHECK(state == HANTEK_DEVICE_OPEN);

    hantek_destroy(device);

    puts("test_mock_device_lifecycle: PASS");
}

static void test_mock_open_failure(void)
{
    static device_fixture_t fixture;

    hantek_device_t *device = NULL;
    hantek_device_state_t state;
    hantek_device_info_t info;

    const int transport_error = -4;

    CHECK(hantek_create(&device)
          == HANTEK_OK);

    CHECK(device_fixture_init(&fixture)
          == HANTEK_OK);

    /* Fail the first transport operation. */

    transport_mock_set_failure(
        &fixture.mock,
        0,
        transport_error);

    CHECK(device_fixture_open(&fixture, device)
          == transport_error);

    CHECK(hantek_get_state(device, &state)
          == HANTEK_OK);

    CHECK(state == HANTEK_DEVICE_CLOSED);

    CHECK(hantek_get_info(device, &info)
          == HANTEK_ERR_INVALID_STATE);

    /*
     * Failed initialization must not prevent
     * a subsequent successful open.
     */

    CHECK(device_fixture_init(&fixture)
          == HANTEK_OK);

    CHECK(device_fixture_open(&fixture, device)
          == HANTEK_OK);

    CHECK(hantek_get_state(device, &state)
          == HANTEK_OK);

    CHECK(state == HANTEK_DEVICE_OPEN);

    hantek_destroy(device);

    puts("test_mock_open_failure: PASS");
}

static void test_mock_transport_timeout(void)
{
    static device_fixture_t fixture;
    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];

    hantek_device_t *device =
        open_configured_device(&fixture);

    hantek_frame_t frame;

    /*
     * START succeeds.
     *
     * The first state query returns the same
     * error code as a readiness timeout.
     */

    transport_mock_set_failure(
        &fixture.mock,
        3,
        HANTEK_ERR_TIMEOUT);

    CHECK(hantek_capture(
        device,
        buffer,
        sizeof(buffer),
        100,
        &frame)
        == HANTEK_ERR_TIMEOUT);

    check_state(
        device,
        HANTEK_DEVICE_ERROR);

    CHECK(frame.data == NULL);
    CHECK(frame.data_len == 0);
    CHECK(frame.sample_count == 0);

    /* Cleanup must still be attempted. */

    CHECK(find_stop_call(&fixture.mock)
          != SIZE_MAX);

    hantek_close(device);

    check_state(
        device,
        HANTEK_DEVICE_CLOSED);

    hantek_destroy(device);

    puts("test_mock_transport_timeout: PASS");
}

static void test_mock_generated_capture(void)
{
    static device_fixture_t fixture;
    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];

    hantek_device_t *device =
        open_configured_device(&fixture);

    hantek_frame_t frame;

    device_fixture_enable_acquisition(
        &fixture,
        132);

    CHECK(hantek_capture(
        device,
        buffer,
        sizeof(buffer),
        100,
        &frame)
        == HANTEK_OK);

    check_state(
        device,
        HANTEK_DEVICE_CONFIGURED);

    CHECK(frame.triggered);

    CHECK(frame.sample_count ==
          HANTEK_BUFFER_LEN);

    CHECK(fixture.acquisition.generated_frames == 1);

    for (uint32_t i = 0;
         i < frame.sample_count;
         i++) {

        uint8_t sample;

        CHECK(hantek_frame_get_sample(
            &frame,
            0,
            i,
            &sample)
            == HANTEK_OK);

        CHECK(sample == 132);
    }

    hantek_destroy(device);

    puts("test_mock_generated_capture: PASS");
}

static void check_zero_status(
    const hantek_device_t *device,
    unsigned expected_count,
    const unsigned expected[HANTEK_ADC_MODE_COUNT][HANTEK_BW_MODE_COUNT])
{
    hantek_zero_status_t status;

    CHECK(hantek_zero_get_status(device, &status) == HANTEK_OK);
    CHECK(status.total_coefficients == 288);
    CHECK(status.valid_coefficients == expected_count);

    for (unsigned m = 0; m < HANTEK_ADC_MODE_COUNT; m++)
        for (unsigned bw = 0; bw < HANTEK_BW_MODE_COUNT; bw++)
            CHECK(status.valid_by_mode_bw[m][bw] == expected[m][bw]);

    if (expected_count == 0) {
        CHECK(status.timestamp == 0);
    } else {
        int64_t timestamp;
        CHECK(hantek_zero_get_timestamp(device, &timestamp) == HANTEK_OK);
        CHECK(status.timestamp == timestamp);
    }
}


static void test_zero_status(void)
{
    static device_fixture_t fixture;
    static const unsigned empty[HANTEK_ADC_MODE_COUNT][HANTEK_BW_MODE_COUNT] = {0};
    hantek_device_t *device = open_mock_device(&fixture);
    hantek_zero_status_t status;
    unsigned char original[sizeof(status)];

    transport_mock_reset_trace(&fixture.mock);
    check_zero_status(device, 0, empty);
    CHECK(fixture.mock.call_count == 0);

    memset(&status, 0xA5, sizeof(status));
    memcpy(original, &status, sizeof(status));

    CHECK(hantek_zero_get_status(NULL, &status) ==
          HANTEK_ERR_INVALID_PARAMETER);
    CHECK(hantek_zero_get_status(device, NULL) ==
          HANTEK_ERR_INVALID_PARAMETER);
    CHECK(memcmp(original, &status, sizeof(status)) == 0);
    CHECK(fixture.mock.call_count == 0);

    hantek_close(device);

    CHECK(hantek_zero_get_status(device, &status) ==
          HANTEK_ERR_INVALID_STATE);
    CHECK(memcmp(original, &status, sizeof(status)) == 0);

    hantek_destroy(device);

    puts("test_zero_status: PASS");
}


static void test_mock_quick_zero_success(void)
{
    static device_fixture_t fixture;
    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];

    hantek_device_t *device =
        open_configured_device(&fixture);

    hantek_zero_report_t report;

    hantek_config_t before;
    hantek_config_t after;

    CHECK(hantek_get_config(device, &before)
          == HANTEK_OK);

    device_fixture_enable_acquisition(
        &fixture,
        132);

    CHECK(hantek_zero_calibrate_all(
        device,
        buffer,
        sizeof(buffer),
        100,
        &report)
        == HANTEK_OK);

    CHECK(report.committed);

    CHECK(report.calibration_status ==
          HANTEK_OK);

    CHECK(report.restore_status ==
          HANTEK_OK);

    CHECK(report.completed_ranges ==
          HANTEK_VDIV_COUNT);

    CHECK(report.mode == 4);

    CHECK(fixture.acquisition.generated_frames == 72);

    check_state(
        device,
        HANTEK_DEVICE_CONFIGURED);

    /*
     * Validate all measured corrections.
     */

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS;
         ch++) {

        for (unsigned v = 0;
             v < HANTEK_VDIV_COUNT;
             v++) {

            const hantek_zero_result_t *r =
                &report.results[ch][v];

            CHECK(r->valid);
            CHECK(!r->saturated);

            CHECK(r->frame_count == 5);

            CHECK(r->sample_count ==
                  5 * HANTEK_BUFFER_LEN);

            CHECK(r->mean == 132.0);
            CHECK(r->min == 132.0);
            CHECK(r->max == 132.0);

            CHECK(r->stddev == 0.0);

            CHECK(fabs(
                r->correction -
                (132.0 - r->static_zero))
                < 1e-9);
        }
    }

    /*
     * Verify original configuration.
     */

    CHECK(hantek_get_config(device, &after)
          == HANTEK_OK);

    CHECK(after.timebase == before.timebase);

    CHECK(after.trigger.sweep ==
          before.trigger.sweep);

    CHECK(after.trigger.source ==
          before.trigger.source);

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS;
         ch++) {

        CHECK(after.channels[ch].enabled ==
              before.channels[ch].enabled);

        CHECK(after.channels[ch].vdiv ==
              before.channels[ch].vdiv);
    }

    /*
     * Verify committed runtime correction.
     */

    double correction;

    CHECK(hantek_zero_get(
        device,
        0,
        &correction)
        == HANTEK_OK);

    CHECK(fabs(
        correction -
        report.results[0][before.channels[0].vdiv]
            .correction)
        < 1e-9);

    printf("Calibration transport calls: %zu\n",
           fixture.mock.call_count);

    static const unsigned expected[HANTEK_ADC_MODE_COUNT][HANTEK_BW_MODE_COUNT] =
        {{0, 0}, {0, 0}, {48, 0}};

    transport_mock_reset_trace(&fixture.mock);
    check_zero_status(device, 48, expected);
    CHECK(fixture.mock.call_count == 0);

    hantek_destroy(device);

    puts("test_mock_quick_zero_success: PASS");
}

static void test_mock_quick_zero_rollback(void)
{
    static device_fixture_t fixture;

    static uint8_t buffer[
        HANTEK_MAX_FRAME_BYTES];

    double before[HANTEK_MAX_CHANNELS]
                 [HANTEK_VDIV_COUNT];

    double after[HANTEK_MAX_CHANNELS]
                [HANTEK_VDIV_COUNT];

    hantek_zero_report_t report;

    int64_t timestamp_before;
    int64_t timestamp_after;

    hantek_device_t *device =
        open_configured_device(&fixture);

    /*
     * Establish valid runtime calibration.
     */

    device_fixture_enable_acquisition(
        &fixture, 132);

    CHECK(hantek_zero_calibrate_all(
        device,
        buffer,
        sizeof(buffer),
        100,
        &report)
        == HANTEK_OK);

    CHECK(report.committed);

    CHECK(hantek_zero_get_timestamp(
        device,
        &timestamp_before)
        == HANTEK_OK);

    transport_mock_reset_trace(
        &fixture.mock);

    read_all_zero_corrections(
        device, before);

    /*
     * Start another calibration with
     * different ADC values.
     */

    transport_mock_reset_trace(
        &fixture.mock);

    device_fixture_enable_acquisition(
        &fixture, 140);

    /*
     * First range succeeds.
     * Second range becomes saturated.
     */

    device_fixture_set_saturation(
        &fixture, 6);

    int rc = hantek_zero_calibrate_all(
        device,
        buffer,
        sizeof(buffer),
        100,
        &report);

    CHECK(rc == HANTEK_ERR_BAD_CALIBRATION);

    CHECK(!report.committed);

    CHECK(report.completed_ranges == 1);

    CHECK(report.calibration_status ==
          HANTEK_ERR_BAD_CALIBRATION);

    CHECK(report.restore_status ==
          HANTEK_OK);

    check_state(
        device,
        HANTEK_DEVICE_CONFIGURED);

    /*
     * Verify that the first range really
     * produced different corrections.
     */

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS;
         ch++) {

        const hantek_zero_result_t *r =
            &report.results[ch][HANTEK_VDIV_2MV];

        CHECK(r->valid);
        CHECK(r->mean == 140.0);

        CHECK(fabs(
            r->correction -
            before[ch][HANTEK_VDIV_2MV] -
            8.0) < 1e-9);
    }

    /*
     * Verify saturation in the second range.
     */

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS;
         ch++) {

        CHECK(report.results[ch]
            [HANTEK_VDIV_5MV].saturated);
    }

    /*
     * Verify that all previous corrections
     * remain unchanged.
     */

    transport_mock_reset_trace(
        &fixture.mock);

    read_all_zero_corrections(
        device, after);

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS;
         ch++) {

        for (unsigned v = 0;
             v < HANTEK_VDIV_COUNT;
             v++) {

            CHECK(before[ch][v] ==
                  after[ch][v]);
        }
    }

    /*
     * Failed calibration must not change
     * the calibration timestamp.
     */

    CHECK(hantek_zero_get_timestamp(
        device,
        &timestamp_after)
        == HANTEK_OK);

    CHECK(timestamp_before ==
          timestamp_after);

    hantek_destroy(device);

    puts("test_mock_quick_zero_rollback: PASS");
}

static void test_mock_quick_zero_timeout(void)
{
    static device_fixture_t fixture;

    static uint8_t buffer[
        HANTEK_MAX_FRAME_BYTES];

    double before[HANTEK_MAX_CHANNELS]
                 [HANTEK_VDIV_COUNT];

    double after[HANTEK_MAX_CHANNELS]
                [HANTEK_VDIV_COUNT];

    hantek_zero_report_t report;

    int64_t timestamp_before;
    int64_t timestamp_after;

    hantek_device_t *device =
        open_configured_device(&fixture);

    /*
     * Establish valid runtime calibration.
     */

    device_fixture_enable_acquisition(
        &fixture, 132);

    CHECK(hantek_zero_calibrate_all(
        device,
        buffer,
        sizeof(buffer),
        100,
        &report)
        == HANTEK_OK);

    CHECK(report.committed);

    CHECK(hantek_zero_get_timestamp(
        device,
        &timestamp_before)
        == HANTEK_OK);

    transport_mock_reset_trace(
        &fixture.mock);

    read_all_zero_corrections(
        device, before);

    /*
     * Start a new calibration.
     */

    transport_mock_reset_trace(
        &fixture.mock);

    device_fixture_enable_acquisition(
        &fixture, 140);

    device_fixture_set_timeout(
        &fixture, 6);

    /*
     * First range succeeds.
     * Second range times out.
     */

    int rc = hantek_zero_calibrate_all(
        device,
        buffer,
        sizeof(buffer),
        100,
        &report);

    CHECK(rc == HANTEK_ERR_TIMEOUT);

    CHECK(!report.committed);

    CHECK(report.completed_ranges == 1);

    CHECK(report.calibration_status ==
          HANTEK_ERR_TIMEOUT);

    CHECK(report.restore_status ==
          HANTEK_OK);

    CHECK(fixture.acquisition.generated_frames == 6);

    /*
     * Verify acquisition cleanup.
     */

    CHECK(find_stop_call(&fixture.mock)
          != SIZE_MAX);

    check_state(
        device,
        HANTEK_DEVICE_CONFIGURED);

    /*
     * Verify previous calibration.
     */

    transport_mock_reset_trace(
        &fixture.mock);

    read_all_zero_corrections(
        device, after);

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS;
         ch++) {

        for (unsigned v = 0;
             v < HANTEK_VDIV_COUNT;
             v++) {

            CHECK(before[ch][v] ==
                  after[ch][v]);
        }
    }

    CHECK(hantek_zero_get_timestamp(
        device,
        &timestamp_after)
        == HANTEK_OK);

    CHECK(timestamp_before ==
          timestamp_after);

    /*
     * Verify that acquisition still works.
     */

    transport_mock_reset_trace(
        &fixture.mock);

    device_fixture_enable_acquisition(
        &fixture, 132);

    hantek_frame_t frame;

    CHECK(hantek_capture(
        device,
        buffer,
        sizeof(buffer),
        100,
        &frame)
        == HANTEK_OK);

    CHECK(frame.sample_count ==
          HANTEK_BUFFER_LEN);

    /*
     * Previously committed correction
     * must still be applied.
     */

    CHECK(fabs(
        frame.scaling[0].zero_code -
        132.0) < 1e-9);

    hantek_destroy(device);

    puts("test_mock_quick_zero_timeout: PASS");
}

static void test_mock_quick_zero_communication_failure(void)
{
    static device_fixture_t fixture;

    static uint8_t buffer[
        HANTEK_MAX_FRAME_BYTES];

    hantek_zero_report_t report;
    hantek_config_t config;
    hantek_frame_t frame;

    const int transport_error = -4;

    hantek_device_t *device =
        open_configured_device(&fixture);

    /*
     * Establish valid runtime calibration.
     */

    device_fixture_enable_acquisition(
        &fixture, 132);

    CHECK(hantek_zero_calibrate_all(
        device,
        buffer,
        sizeof(buffer),
        100,
        &report)
        == HANTEK_OK);

    CHECK(report.committed);

    /*
     * Start another calibration.
     */

    transport_mock_reset_trace(
        &fixture.mock);

    device_fixture_enable_acquisition(
        &fixture, 140);

    device_fixture_set_failure(
        &fixture,
        6,
        transport_error);

    int rc = hantek_zero_calibrate_all(
        device,
        buffer,
        sizeof(buffer),
        100,
        &report);

    /*
     * Verify transaction failure.
     */

    CHECK(rc == transport_error);

    CHECK(!report.committed);

    CHECK(report.completed_ranges == 1);

    CHECK(report.calibration_status ==
          transport_error);

    CHECK(report.restore_status ==
          HANTEK_ERR_INVALID_STATE);

    CHECK(fixture.acquisition.generated_frames == 6);

    check_state(
        device,
        HANTEK_DEVICE_ERROR);

    /*
     * Verify that STOP was attempted.
     */

    size_t stop_call =
        find_stop_call(&fixture.mock);

    CHECK(stop_call != SIZE_MAX);

    /*
     * STOP must be the last transport call.
     * No configuration restoration is allowed.
     */

    CHECK(fixture.mock.call_count ==
          stop_call + 1);

    /*
     * Hardware-dependent operations
     * must be rejected.
     */

    size_t calls = fixture.mock.call_count;

    CHECK(hantek_get_config(
        device, &config)
        == HANTEK_ERR_INVALID_STATE);

    CHECK(hantek_capture(
        device,
        buffer,
        sizeof(buffer),
        100,
        &frame)
        == HANTEK_ERR_INVALID_STATE);

    CHECK(hantek_zero_calibrate_all(
        device,
        buffer,
        sizeof(buffer),
        100,
        &report)
        == HANTEK_ERR_INVALID_STATE);

    CHECK(fixture.mock.call_count == calls);

    /*
     * Explicit device recovery.
     */

    hantek_close(device);

    check_state(
        device,
        HANTEK_DEVICE_CLOSED);

    CHECK(device_fixture_init(&fixture)
          == HANTEK_OK);

    CHECK(device_fixture_open(
        &fixture, device)
        == HANTEK_OK);

    CHECK(hantek_config_default(&config)
          == HANTEK_OK);

    CHECK(hantek_configure(device, &config)
          == HANTEK_OK);

    check_state(
        device,
        HANTEK_DEVICE_CONFIGURED);

    transport_mock_reset_trace(
        &fixture.mock);

    device_fixture_enable_acquisition(
        &fixture, 132);

    CHECK(hantek_capture(
        device,
        buffer,
        sizeof(buffer),
        100,
        &frame)
        == HANTEK_OK);

    hantek_destroy(device);

    puts(
        "test_mock_quick_zero_communication_failure: PASS");
}

static void test_mock_quick_zero_restore_failure(void)
{
    static device_fixture_t fixture;

    static uint8_t buffer[
        HANTEK_MAX_FRAME_BYTES];

    size_t restore_call = SIZE_MAX;

    const int transport_error = -4;

    for (unsigned pass = 0;
         pass < 2;
         pass++) {

        hantek_device_t *device =
            open_configured_device(&fixture);

        hantek_zero_report_t report;

        device_fixture_enable_acquisition(
            &fixture, 132);

        if (pass == 1) {

            transport_mock_set_failure(
                &fixture.mock,
                restore_call,
                transport_error);
        }

        int rc = hantek_zero_calibrate_all(
            device,
            buffer,
            sizeof(buffer),
            100,
            &report);

        /*
         * Both passes must complete
         * all calibration measurements.
         */

        CHECK(report.completed_ranges ==
              HANTEK_VDIV_COUNT);

        CHECK(report.calibration_status ==
              HANTEK_OK);

        CHECK(fixture.acquisition.generated_frames == 72);

        for (unsigned ch = 0;
             ch < HANTEK_MAX_CHANNELS;
             ch++) {

            for (unsigned v = 0;
                 v < HANTEK_VDIV_COUNT;
                 v++) {

                CHECK(report.results[ch][v].valid);
            }
        }

        if (pass == 0) {

            /*
             * Successful reference run.
             */

            CHECK(rc == HANTEK_OK);
            CHECK(report.committed);

            CHECK(report.restore_status ==
                  HANTEK_OK);

            check_state(
                device,
                HANTEK_DEVICE_CONFIGURED);

            restore_call =
                find_restore_call(&fixture.mock);

            CHECK(restore_call != SIZE_MAX);

            CHECK(fixture.mock.calls[
                restore_call].type ==
                MOCK_CONTROL_OUT);

            printf(
                "Restore starts at call: %zu\n",
                restore_call);

        } else {

            /*
             * All measurements succeeded,
             * but restoration failed.
             */

            CHECK(rc == transport_error);

            CHECK(!report.committed);

            CHECK(report.restore_status ==
                  transport_error);

            check_state(
                device,
                HANTEK_DEVICE_ERROR);

            /*
             * No further transport operations
             * after restoration failure.
             */

            CHECK(fixture.mock.call_count ==
                  restore_call + 1);

            hantek_config_t config;
            hantek_frame_t frame;

            size_t calls =
                fixture.mock.call_count;

            CHECK(hantek_get_config(
                device, &config)
                == HANTEK_ERR_INVALID_STATE);

            CHECK(hantek_capture(
                device,
                buffer,
                sizeof(buffer),
                100,
                &frame)
                == HANTEK_ERR_INVALID_STATE);

            CHECK(fixture.mock.call_count ==
                  calls);
        }

        hantek_close(device);

        check_state(
            device,
            HANTEK_DEVICE_CLOSED);

        hantek_destroy(device);
    }

    puts(
        "test_mock_quick_zero_restore_failure: PASS");
}

/* One shared large trace, used by long tests only. */
#define FULL_TEST_TRACE_CAPACITY 65536u
static mock_call_t full_test_trace[FULL_TEST_TRACE_CAPACITY];

typedef double full_test_table_t
    [HANTEK_MAX_CHANNELS][HANTEK_VDIV_COUNT][HANTEK_ADC_MODE_COUNT][2];

static const uint8_t full_test_timebases[] = {3, 7, 15};


static void enable_full_trace(device_fixture_t *fixture)
{
    transport_mock_reset_trace(&fixture->mock);

    CHECK(transport_mock_set_trace_buffer(
        &fixture->mock, full_test_trace,
        FULL_TEST_TRACE_CAPACITY) == HANTEK_OK);
}


static void full_test_key_config(
    hantek_config_t *cfg,
    unsigned ch,
    unsigned v,
    unsigned m,
    unsigned bw)
{
    CHECK(hantek_config_default(cfg) == HANTEK_OK);
    cfg->timebase = full_test_timebases[m];

    for (unsigned i = 0; i < HANTEK_MAX_CHANNELS; i++) {

        cfg->channels[i].enabled = i == ch;
        cfg->channels[i].position = 128;
        cfg->channels[i].vdiv = (hantek_vdiv_t)v;
        cfg->channels[i].coupling = HANTEK_COUPLING_DC;
        cfg->channels[i].bandwidth_limit = bw != 0;
    }

    cfg->trigger.source = (uint8_t)ch;
}


static void full_test_check_config(
    const hantek_config_t *a,
    const hantek_config_t *b)
{
    CHECK(a->timebase == b->timebase);
    CHECK(a->buffer_len == b->buffer_len);
    CHECK(a->trigger.source == b->trigger.source);
    CHECK(a->trigger.level == b->trigger.level);
    CHECK(a->trigger.slope == b->trigger.slope);
    CHECK(a->trigger.sweep == b->trigger.sweep);
    CHECK(a->trigger.horizontal_position_percent ==
          b->trigger.horizontal_position_percent);

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {

        CHECK(a->channels[ch].enabled == b->channels[ch].enabled);
        CHECK(a->channels[ch].vdiv == b->channels[ch].vdiv);
        CHECK(a->channels[ch].position == b->channels[ch].position);
        CHECK(a->channels[ch].coupling == b->channels[ch].coupling);
        CHECK(a->channels[ch].bandwidth_limit ==
              b->channels[ch].bandwidth_limit);
    }
}


/*
 * Synthetic code depends on the actual active configuration.
 * At the sensitive range, add the actual channel mask.
 * The callback performs no transport operations.
 */
static uint8_t full_test_sample(void *ctx)
{
    hantek_device_t *device = ctx;
    hantek_config_t cfg;

    CHECK(hantek_get_config(device, &cfg) == HANTEK_OK);

    const hantek_channel_config_t *c =
        &cfg.channels[cfg.trigger.source];

    unsigned code = 120u + cfg.timebase + (unsigned)c->vdiv
        + (c->bandwidth_limit ? 8u : 0u);

    if (cfg.timebase == 7 && c->vdiv == HANTEK_VDIV_2MV) {

        for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {

            if (cfg.channels[ch].enabled)
                code += 1u << ch;
        }
    }

    CHECK(code < 255u);
    return (uint8_t)code;
}


/* Obtain reference zero codes before any runtime calibration. */
static void full_test_reference(
    hantek_device_t *device,
    full_test_table_t reference)
{
    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++)
        for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++)
            for (unsigned m = 0; m < HANTEK_ADC_MODE_COUNT; m++)
                for (unsigned bw = 0; bw < 2; bw++) {

                    hantek_config_t cfg;
                    hantek_scaling_t scaling;

                    full_test_key_config(&cfg, ch, v, m, bw);

                    CHECK(hantek_get_scaling(
                        device, &cfg, ch, &scaling) == HANTEK_OK);

                    reference[ch][v][m][bw] = scaling.zero_code;
                }
}


/* Read all keys through the public API, including both BW modes. */
static void full_test_check_table(
    hantek_device_t *device,
    full_test_table_t expected)
{
    hantek_config_t saved, cfg;

    CHECK(hantek_get_config(device, &saved) == HANTEK_OK);

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++)
        for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++)
            for (unsigned m = 0; m < HANTEK_ADC_MODE_COUNT; m++)
                for (unsigned bw = 0; bw < 2; bw++) {

                    full_test_key_config(&cfg, ch, v, m, bw);

                    CHECK(hantek_configure(device, &cfg) == HANTEK_OK);

                    double correction;

                    CHECK(hantek_zero_get(
                        device, ch, &correction) == HANTEK_OK);

                    CHECK(fabs(correction -
                        expected[ch][v][m][bw]) < 1e-9);
                }

    CHECK(hantek_configure(device, &saved) == HANTEK_OK);
}


static void test_mock_full_zero_success(void)
{
    static device_fixture_t fixture;
    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];
    static hantek_zero_full_report_t report;
    full_test_table_t reference, expected;
    static const unsigned full_coverage[HANTEK_ADC_MODE_COUNT][HANTEK_BW_MODE_COUNT] =
        {{48, 48}, {48, 48}, {48, 48}};

    hantek_device_t *device = open_configured_device(&fixture);
    enable_full_trace(&fixture);

    hantek_config_t saved, actual;

    CHECK(hantek_get_config(device, &saved) == HANTEK_OK);

    full_test_reference(device, reference);

    device_fixture_enable_acquisition(&fixture, 132);
    device_fixture_set_sample_generator(
        &fixture, full_test_sample, device);

    CHECK(hantek_zero_calibrate_full(
        device, buffer, sizeof(buffer), 100, &report) == HANTEK_OK);

    CHECK(report.committed);
    CHECK(report.calibration_status == HANTEK_OK);
    CHECK(report.restore_attempted);
    CHECK(report.restore_status == HANTEK_OK);
    CHECK(report.completed_configurations == 184);
    CHECK(report.valid_coefficients == 288);
    CHECK(report.saturated_coefficients == 0);
    CHECK(fixture.acquisition.generated_frames == 1484);

    CHECK(hantek_get_config(device, &actual) == HANTEK_OK);
    full_test_check_config(&saved, &actual);

    /* Independently computed mask statistics for each channel. */
    static const double mean_mask[] = {4.5, 5.25, 6.75, 9.75};
    static const unsigned min_mask[] = {1, 2, 4, 8};
    static const unsigned max_mask[] = {9, 10, 12, 12};

    uint64_t processed = 0;

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++)
        for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++)
            for (unsigned m = 0; m < HANTEK_ADC_MODE_COUNT; m++)
                for (unsigned bw = 0; bw < 2; bw++) {

                    const hantek_zero_full_result_t *r =
                        &report.results[ch][v][m][bw];

                    bool averaged = v == HANTEK_VDIV_2MV && m == 1;
                    double base = 120.0 + full_test_timebases[m]
                        + v + 8u * bw - reference[ch][v][m][bw];

                    double mean = base + (averaged ? mean_mask[ch] : 0);
                    double minimum = base + (averaged ? min_mask[ch] : 0);
                    double maximum = base + (averaged ? max_mask[ch] : 0);

                    CHECK(r->valid && !r->saturated);
                    CHECK(r->measurements == (averaged ? 4u : 1u));
                    CHECK(r->sample_count ==
                          (averaged ? 80u : 5u) * HANTEK_BUFFER_LEN);

                    CHECK(fabs(r->correction - mean) < 1e-9);
                    CHECK(fabs(r->min_correction - minimum) < 1e-9);
                    CHECK(fabs(r->max_correction - maximum) < 1e-9);

                    expected[ch][v][m][bw] = mean;
                    processed += r->sample_count;
                }

    CHECK(processed == report.processed_samples);

    printf("Full calibration transport calls: %zu\n",
           fixture.mock.call_count);

    transport_mock_reset_trace(&fixture.mock);
    full_test_check_table(device, expected);
    check_zero_status(device, 288, full_coverage);

    int64_t timestamp;

    CHECK(hantek_zero_get_timestamp(device, &timestamp) == HANTEK_OK);

    char filename[] = "/tmp/hantek-full-zero-XXXXXX";
    int fd = mkstemp(filename);

    CHECK(fd >= 0);
    CHECK(close(fd) == 0);
    CHECK(hantek_zero_save(device, filename) == HANTEK_OK);
    hantek_destroy(device);

    /*
     * Reopen a fresh context with the same synthetic factory
     * calibration. Verify the persisted 288 keys and timestamp.
     */
    device = open_configured_device(&fixture);
    enable_full_trace(&fixture);

    CHECK(hantek_zero_load(device, filename) == HANTEK_OK);
    CHECK(unlink(filename) == 0);

    int64_t loaded_timestamp;
    CHECK(hantek_zero_get_timestamp(
        device, &loaded_timestamp) == HANTEK_OK);
    CHECK(loaded_timestamp == timestamp);

    full_test_check_table(device, expected);
    check_zero_status(device, 288, full_coverage);

    /*
     * Quick calibration replaces exactly mode 4 / BW OFF.
     */
    transport_mock_reset_trace(&fixture.mock);
    device_fixture_enable_acquisition(&fixture, 148);

    hantek_zero_report_t quick;

    CHECK(hantek_zero_calibrate_all(
        device, buffer, sizeof(buffer), 100, &quick) == HANTEK_OK);

    CHECK(quick.committed);
    CHECK(fixture.acquisition.generated_frames == 72);

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++)
        for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++)
            expected[ch][v][2][0] = 148.0 - reference[ch][v][2][0];

    transport_mock_reset_trace(&fixture.mock);
    full_test_check_table(device, expected);
    check_zero_status(device, 288, full_coverage);
    CHECK(hantek_zero_get_timestamp(
        device, &loaded_timestamp) == HANTEK_OK);
    CHECK(loaded_timestamp == timestamp);

    hantek_destroy(device);

    puts("test_mock_full_zero_success: PASS (averaging, persistence, quick-zero preservation)");
}


static void test_mock_full_zero_rollback(void)
{
    static device_fixture_t fixture;
    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];
    static hantek_zero_full_report_t report;

    hantek_device_t *device = open_configured_device(&fixture);
    enable_full_trace(&fixture);

    device_fixture_enable_acquisition(&fixture, 132);

    hantek_zero_report_t quick;

    CHECK(hantek_zero_calibrate_all(
        device, buffer, sizeof(buffer), 100, &quick) == HANTEK_OK);

    double before[HANTEK_MAX_CHANNELS][HANTEK_VDIV_COUNT];
    double after[HANTEK_MAX_CHANNELS][HANTEK_VDIV_COUNT];

    int64_t timestamp_before, timestamp_after;

    CHECK(hantek_zero_get_timestamp(
        device, &timestamp_before) == HANTEK_OK);

    transport_mock_reset_trace(&fixture.mock);
    read_all_zero_corrections(device, before);

    hantek_config_t saved, actual;

    CHECK(hantek_get_config(device, &saved) == HANTEK_OK);

    for (unsigned pass = 0; pass < 2; pass++) {

        transport_mock_reset_trace(&fixture.mock);
        device_fixture_enable_acquisition(&fixture, 140);

        if (pass == 0)
            device_fixture_set_saturation(&fixture, 6);
        else
            device_fixture_set_timeout(&fixture, 6);

        int expected_error = pass == 0
            ? HANTEK_ERR_BAD_CALIBRATION : HANTEK_ERR_TIMEOUT;

        CHECK(hantek_zero_calibrate_full(
            device, buffer, sizeof(buffer), 100, &report) == expected_error);

        CHECK(!report.committed);
        CHECK(report.calibration_status == expected_error);
        CHECK(report.completed_configurations == 1);
        CHECK(report.valid_coefficients == 1);
        CHECK(report.restore_attempted);
        CHECK(report.restore_status == HANTEK_OK);
        if (pass == 0)
            CHECK(report.saturated_coefficients == 1);

        CHECK(hantek_get_config(device, &actual) == HANTEK_OK);
        full_test_check_config(&saved, &actual);

        transport_mock_reset_trace(&fixture.mock);
        read_all_zero_corrections(device, after);

        for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++)
            for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++)
                CHECK(before[ch][v] == after[ch][v]);

        /* The newly measured mode-1 coefficient must not exist. */
        hantek_config_t cfg;
        full_test_key_config(&cfg, 0, HANTEK_VDIV_2MV, 0, 0);
        CHECK(hantek_configure(device, &cfg) == HANTEK_OK);
        double correction;
        CHECK(hantek_zero_get(device, 0, &correction) ==
              HANTEK_ERR_INVALID_STATE);
        CHECK(hantek_configure(device, &saved) == HANTEK_OK);

        CHECK(hantek_zero_get_timestamp(
            device, &timestamp_after) == HANTEK_OK);
        CHECK(timestamp_after == timestamp_before);
    }

    hantek_destroy(device);
    puts("test_mock_full_zero_rollback: PASS (saturation and timeout)");
}


static void test_mock_full_zero_restore_failure(void)
{
    static device_fixture_t fixture;
    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];
    static hantek_zero_full_report_t report;

    size_t restore_call = SIZE_MAX;
    const int transport_error = -4;

    for (unsigned pass = 0; pass < 2; pass++) {

        hantek_device_t *device = open_configured_device(&fixture);
        enable_full_trace(&fixture);
        device_fixture_enable_acquisition(&fixture, 132);

        if (pass == 1)
            transport_mock_set_failure(
                &fixture.mock, restore_call, transport_error);

        int rc = hantek_zero_calibrate_full(
            device, buffer, sizeof(buffer), 100, &report);

        CHECK(report.completed_configurations == 184);
        CHECK(report.valid_coefficients == 288);
        CHECK(report.calibration_status == HANTEK_OK);
        CHECK(report.restore_attempted);
        CHECK(fixture.acquisition.generated_frames == 1484);

        if (pass == 0) {

            CHECK(rc == HANTEK_OK && report.committed);

            restore_call = find_restore_call(&fixture.mock);
            CHECK(restore_call != SIZE_MAX);
            CHECK(transport_mock_trace(&fixture.mock)
                  [restore_call].type == MOCK_CONTROL_OUT);

        } else {

            CHECK(rc == transport_error);
            CHECK(!report.committed);
            CHECK(report.restore_status == transport_error);
            check_state(device, HANTEK_DEVICE_ERROR);
            CHECK(fixture.mock.call_count == restore_call + 1);
        }

        hantek_destroy(device);
    }

    puts("test_mock_full_zero_restore_failure: PASS");
}


static void test_mock_full_zero_invalid_parameters(void)
{
    static device_fixture_t fixture;
    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];
    static hantek_zero_full_report_t report;

    hantek_device_t *device = open_configured_device(&fixture);

    CHECK(hantek_zero_calibrate_full(
        NULL, buffer, sizeof(buffer), 100, &report) ==
        HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_calibrate_full(
        device, NULL, sizeof(buffer), 100, &report) ==
        HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_calibrate_full(
        device, buffer, sizeof(buffer), 0, &report) ==
        HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_calibrate_full(
        device, buffer, sizeof(buffer), 100, NULL) ==
        HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_calibrate_full(
        device, buffer, sizeof(buffer) - 1, 100, &report) ==
        HANTEK_ERR_BUFFER_TOO_SMALL);

    CHECK(!report.committed && !report.restore_attempted);
    CHECK(fixture.mock.call_count == 0);

    hantek_close(device);
    CHECK(hantek_zero_calibrate_full(
        device, buffer, sizeof(buffer), 100, &report) ==
        HANTEK_ERR_INVALID_STATE);

    hantek_destroy(device);
    puts("test_mock_full_zero_invalid_parameters: PASS");
}


int main(void)
{
    test_create_destroy();
    test_create_invalid_parameter();
    test_destroy_null();
    test_multiple_instances();

    test_open_null();
    test_close_null();
    test_close_closed_device();

    test_closed_device_operations();
    test_invalid_parameters();
    test_default_config();
    test_capture_closed_device();
    test_capture_invalid_parameters();

    test_zero_invalid_parameters();
    test_zero_closed_device();
    test_initial_state();
    test_invalid_transport();
    test_mock_device_lifecycle();
    test_mock_open_failure();

    test_mock_configure();
    test_mock_invalid_config();
    test_mock_configure_failure();
    test_mock_capture_small_buffer();
    test_mock_capture_timeout();
    test_mock_capture_stop_failure();
    test_mock_capture_communication_failure();
    test_mock_transport_timeout();
    test_mock_generated_capture();

    test_zero_status();
    test_mock_quick_zero_success();
    test_mock_quick_zero_rollback();
    test_mock_quick_zero_timeout();
    test_mock_quick_zero_communication_failure();
    test_mock_quick_zero_restore_failure();

    test_mock_full_zero_invalid_parameters();
    test_mock_full_zero_success();
    test_mock_full_zero_rollback();
    test_mock_full_zero_restore_failure();

    printf("All device tests passed\n");

    return EXIT_SUCCESS;
}
