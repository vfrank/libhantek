#ifndef HANTEK_DEVICE_FIXTURE_H
#define HANTEK_DEVICE_FIXTURE_H

#include "hantek.h"
#include "protocol.h"
#include "transport_mock.h"

typedef struct {
    uint8_t sample_code;
    unsigned generated_frames;

    unsigned saturate_after;
    unsigned timeout_after;
    unsigned fail_after;

    int acquisition_error;
    bool ready;

} acquisition_simulator_t;

typedef struct {
    transport_mock_t mock;

    uint8_t reset_response[HANTEK_PACKET_HS];

    uint8_t info_response[HANTEK_INFO_LEN];

    uint8_t calibration_response[
        HANTEK_CAL_WORDS * 2];

    uint8_t amplitude_response[
        (HANTEK_AMP_WORDS + 1) * 2];

    /* Acquisition simulation. */

    bool acquisition_ready;

    acquisition_simulator_t acquisition;
} device_fixture_t;

int device_fixture_init(
    device_fixture_t *fixture);

int device_fixture_open(
    device_fixture_t *fixture,
    hantek_device_t *device);

void device_fixture_enable_acquisition(
    device_fixture_t *fixture,
    uint8_t sample_code);

void device_fixture_set_saturation(
    device_fixture_t *fixture,
    unsigned after_frames);

void device_fixture_set_timeout(
    device_fixture_t *fixture,
    unsigned after_frames);

void device_fixture_set_failure(
    device_fixture_t *fixture,
    unsigned after_frames,
    int error);
#endif
