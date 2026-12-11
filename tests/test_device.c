#include <stdio.h>
#include <stdlib.h>

#include "hantek.h"


#define CHECK(expr)                                      \
    do {                                                 \
        if (!(expr)) {                                   \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", \
                    __FILE__, __LINE__, #expr);           \
            exit(EXIT_FAILURE);                          \
        }                                                \
    } while (0)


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

    printf("All device tests passed\n");

    return EXIT_SUCCESS;
}
