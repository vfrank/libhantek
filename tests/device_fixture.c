#include <string.h>
#include <limits.h>

#include "device_fixture.h"
#include "hantek_internal.h"
#include "hantek_error.h"

static void write_le16(
    uint8_t *dst,
    uint16_t value)
{
    dst[0] = (uint8_t)value;
    dst[1] = (uint8_t)(value >> 8);
}

static int generate_bulk_response(
    void *ctx,
    const mock_call_t *command,
    uint8_t *data,
    size_t len)
{
    device_fixture_t *fixture = ctx;

    if (command->len < 2)
        return HANTEK_ERR_PROTOCOL;

    switch (command->data[0]) {

        /*
         * Acquisition state.
         */

       case 0x06: {

                     if (fixture->generated_frames >=
                           fixture->fail_after) {

                        return fixture->acquisition_error;
                     }

                     if (len < 2)
                        return HANTEK_ERR_BUFFER_TOO_SMALL;

                     bool ready =
                        fixture->acquisition_ready &&
                        fixture->generated_frames <
                        fixture->timeout_after;

                     memset(data, 0, len);

                     write_le16(
                           data,
                           ready ? 0xC403 : 0xC400);

                     return (int)len;
                  }

        /*
         * Acquisition buffer status.
         */

        case 0x0D:

            if (len < 4)
                return HANTEK_ERR_BUFFER_TOO_SMALL;

            memset(data, 0, len);

            write_le16(&data[0], 0x2000);
            write_le16(&data[2], 0x4000);

            return (int)len;

        /*
         * Waveform readback.
         */

        case 0x05: {

            if (command->len != 4)
                return HANTEK_ERR_PROTOCOL;

            uint32_t words =
                (uint32_t)command->data[2] |
                ((uint32_t)command->data[3] << 8);

            size_t bytes = (size_t)words * 2;

            if (bytes != len)
                return HANTEK_ERR_PROTOCOL;

            uint8_t code = fixture->sample_code;

            if (fixture->generated_frames >=
                fixture->saturate_after) {

                code = 255;
            }

            memset(data, code, len);

            fixture->generated_frames++;

            return (int)len;
        }

        default:
            return HANTEK_ERR_PROTOCOL;
    }
}

int device_fixture_init(
    device_fixture_t *fixture)
{
    if (!fixture)
        return HANTEK_ERR_INVALID_PARAMETER;

    memset(fixture, 0, sizeof(*fixture));

    transport_mock_init(&fixture->mock);

    transport_mock_set_strict(
        &fixture->mock, true);

    transport_mock_set_control_strict(
        &fixture->mock, true);

    /*
     * FPGA reset response.
     */

    write_le16(
        fixture->reset_response,
        0xE003);

    /*
     * Device identification.
     */

    memcpy(
        &fixture->info_response[6],
        "6000",
        4);

    memcpy(
        &fixture->info_response[14],
        "V1.00",
        5);

    memcpy(
        &fixture->info_response[34],
        "TEST0001",
        8);

    /*
     * Synthetic factory calibration.
     *
     * Alternate lower and upper position words.
     */

    for (size_t i = 0;
         i < HANTEK_CAL_WORDS - 1;
         i++) {

        uint16_t word =
            (i & 1u) ? 50000 : 10000;

        write_le16(
            &fixture->calibration_response[2 * i],
            word);
    }

    write_le16(
        &fixture->calibration_response[
            2 * (HANTEK_CAL_WORDS - 1)],
        HANTEK_CAL_FLAG);

    /*
     * Amplitude calibration with unity trims.
     */

    for (size_t i = 0;
         i < HANTEK_AMP_WORDS;
         i++) {

        write_le16(
            &fixture->amplitude_response[2 * i],
            HANTEK_AMP_UNITY);
    }

    write_le16(
        &fixture->amplitude_response[
            2 * HANTEK_AMP_WORDS],
        HANTEK_AMP_FLAG);

    /*
     * Register bulk reset response.
     */

    int rc = transport_mock_queue_response(
        &fixture->mock,
        fixture->reset_response,
        sizeof(fixture->reset_response));

    if (rc != HANTEK_OK)
        return rc;

    /*
     * Register control responses.
     */

    rc = transport_mock_add_control_response(
        &fixture->mock,
        HANTEK_REQ_AREA,
        HANTEK_AREA_INFO,
        fixture->info_response,
        sizeof(fixture->info_response));

    if (rc != HANTEK_OK)
        return rc;

    rc = transport_mock_add_control_response(
        &fixture->mock,
        HANTEK_REQ_AREA,
        HANTEK_AREA_CALIBRATION,
        fixture->calibration_response,
        sizeof(fixture->calibration_response));

    if (rc != HANTEK_OK)
        return rc;

    rc = transport_mock_add_control_response(
        &fixture->mock,
        HANTEK_REQ_AREA,
        HANTEK_AREA_AMPLITUDE,
        fixture->amplitude_response,
        sizeof(fixture->amplitude_response));

    return rc;
}


int device_fixture_open(
    device_fixture_t *fixture,
    hantek_device_t *device)
{
    if (!fixture || !device)
        return HANTEK_ERR_INVALID_PARAMETER;

    return hantek_open_with_transport(
        device,
        transport_mock_get_transport(
            &fixture->mock));
}

void device_fixture_set_failure(
    device_fixture_t *fixture,
    unsigned after_frames,
    int error)
{
    fixture->fail_after = after_frames;
    fixture->acquisition_error = error;
}

void device_fixture_enable_acquisition(
    device_fixture_t *fixture,
    uint8_t sample_code)
{
    fixture->sample_code = sample_code;

    fixture->generated_frames = 0;

    fixture->saturate_after = UINT_MAX;

    fixture->acquisition_ready = true;

    fixture->timeout_after = UINT_MAX;

    fixture->fail_after = UINT_MAX;

    fixture->acquisition_error = HANTEK_OK;

    transport_mock_set_bulk_generator(
        &fixture->mock,
        generate_bulk_response,
        fixture);
}

void device_fixture_set_timeout(
    device_fixture_t *fixture,
    unsigned after_frames)
{
    fixture->timeout_after = after_frames;
}

void device_fixture_set_saturation(
    device_fixture_t *fixture,
    unsigned after_frames)
{
    fixture->saturate_after = after_frames;
}
