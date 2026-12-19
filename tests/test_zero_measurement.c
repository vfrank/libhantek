#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#include "zero_measurement.h"
#include "hantek_error.h"


#define CHECK(expr)                             \
    do {                                        \
        if (!(expr)) {                          \
            fprintf(stderr,                     \
                "%s:%d: CHECK failed: %s\n",     \
                __FILE__, __LINE__, #expr);       \
            exit(EXIT_FAILURE);                 \
        }                                       \
    } while (0)

#define CHECK_DOUBLE(a, b) \
    CHECK(fabs((a) - (b)) < 1e-9)


static hantek_frame_t make_frame(
    uint8_t *data,
    size_t data_len,
    uint32_t sample_count,
    uint8_t channel_mask,
    uint8_t stride)
{
    hantek_frame_t frame = {
        .data = data,
        .data_len = data_len,
        .sample_count = sample_count,
        .channel_mask = channel_mask,
        .stride = stride
    };

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        frame.scaling[ch].zero_code = 128.0;

        frame.scaling[ch].volts_per_count = 0.004;
    }

    return frame;
}


static void test_init(void)
{
    hantek_zero_measurement_t measurement;

    double correction;

    hantek_zero_measurement_init(&measurement);

    CHECK(measurement.frame_count == 0);
    CHECK(measurement.channel_mask == 0);

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        CHECK(measurement.channels[ch].samples.count
            == 0);

        CHECK(measurement.channels[ch].frame_means.count
            == 0);

        CHECK(!measurement.channels[ch].saturated);

        CHECK(hantek_zero_measurement_get_correction(
            &measurement, ch, &correction)
            == HANTEK_ERR_INVALID_STATE);
    }

    printf("test_init: PASS\n");
}


static void test_single_channel(void)
{
    hantek_zero_measurement_t measurement;

    uint8_t data[] = {
        90, 92, 90, 92
    };

    hantek_frame_t frame = make_frame(
        data, sizeof(data), 4, 0x01, 1);

    hantek_zero_measurement_init(&measurement);

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, &frame) == HANTEK_OK);

    CHECK(measurement.frame_count == 1);

    const hantek_zero_channel_measurement_t *ch =
        &measurement.channels[0];

    CHECK(ch->samples.count == 4);
    CHECK(ch->frame_means.count == 1);

    CHECK_DOUBLE(ch->samples.mean, 91.0);
    CHECK_DOUBLE(ch->samples.min, 90.0);
    CHECK_DOUBLE(ch->samples.max, 92.0);

    CHECK_DOUBLE(
        hantek_statistics_stddev(&ch->samples),
        1.0);

    double correction;

    CHECK(hantek_zero_measurement_get_correction(
        &measurement, 0, &correction)
        == HANTEK_OK);

    CHECK_DOUBLE(correction, -37.0);

    printf("test_single_channel: PASS\n");
}


static void test_four_channels(void)
{
    hantek_zero_measurement_t measurement;

    uint8_t data[] = {
        90, 100, 120, 140,
        92, 104, 126, 148,
        90, 100, 120, 140,
        92, 104, 126, 148
    };

    const double expected_means[] = {
        91.0, 102.0, 123.0, 144.0
    };

    const double expected_stddev[] = {
        1.0, 2.0, 3.0, 4.0
    };

    hantek_frame_t frame = make_frame(
        data, sizeof(data), 4, 0x0F, 4);

    hantek_zero_measurement_init(&measurement);

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, &frame) == HANTEK_OK);

    CHECK(measurement.frame_count == 1);
    CHECK(measurement.channel_mask == 0x0F);

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        const hantek_zero_channel_measurement_t *r =
            &measurement.channels[ch];

        CHECK(r->samples.count == 4);
        CHECK(r->frame_means.count == 1);

        CHECK_DOUBLE(
            r->samples.mean,
            expected_means[ch]);

        CHECK_DOUBLE(
            hantek_statistics_stddev(&r->samples),
            expected_stddev[ch]);

        double correction;

        CHECK(hantek_zero_measurement_get_correction(
            &measurement, ch, &correction)
            == HANTEK_OK);

        CHECK_DOUBLE(
            correction,
            expected_means[ch] - 128.0);
    }

    printf("test_four_channels: PASS\n");
}


static void test_multiple_frames(void)
{
    hantek_zero_measurement_t measurement;

    uint8_t data[4];

    hantek_frame_t frame = make_frame(
        data, sizeof(data), 4, 0x01, 1);

    hantek_zero_measurement_init(&measurement);

    for (unsigned f = 0; f < 5; f++) {

        for (unsigned i = 0; i < 4; i++)
            data[i] = (uint8_t)(90 + f);

        CHECK(hantek_zero_measurement_add_frame(
            &measurement, &frame) == HANTEK_OK);
    }

    const hantek_zero_channel_measurement_t *ch =
        &measurement.channels[0];

    CHECK(measurement.frame_count == 5);

    CHECK(ch->samples.count == 20);
    CHECK(ch->frame_means.count == 5);

    CHECK_DOUBLE(ch->samples.mean, 92.0);
    CHECK_DOUBLE(ch->frame_means.mean, 92.0);

    CHECK_DOUBLE(
        hantek_statistics_stddev(&ch->samples),
        sqrt(2.0));

    CHECK_DOUBLE(
        hantek_statistics_stddev(&ch->frame_means),
        sqrt(2.0));

    double correction;

    CHECK(hantek_zero_measurement_get_correction(
        &measurement, 0, &correction)
        == HANTEK_OK);

    CHECK_DOUBLE(correction, -36.0);

    printf("test_multiple_frames: PASS\n");
}


static void test_unequal_frame_lengths(void)
{
    hantek_zero_measurement_t measurement;

    uint8_t data1[] = {
        90, 90
    };

    uint8_t data2[] = {
        100, 100, 100, 100
    };

    hantek_frame_t frame1 = make_frame(
        data1, sizeof(data1), 2, 0x01, 1);

    hantek_frame_t frame2 = make_frame(
        data2, sizeof(data2), 4, 0x01, 1);

    hantek_zero_measurement_init(&measurement);

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, &frame1) == HANTEK_OK);

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, &frame2) == HANTEK_OK);

    const hantek_zero_channel_measurement_t *ch =
        &measurement.channels[0];

    CHECK(ch->samples.count == 6);
    CHECK(ch->frame_means.count == 2);

    CHECK_DOUBLE(
        ch->samples.mean,
        580.0 / 6.0);

    CHECK_DOUBLE(
        ch->frame_means.mean,
        95.0);

    double correction;

    CHECK(hantek_zero_measurement_get_correction(
        &measurement, 0, &correction)
        == HANTEK_OK);

    CHECK_DOUBLE(
        correction,
        580.0 / 6.0 - 128.0);

    printf("test_unequal_frame_lengths: PASS\n");
}


static void test_saturation(void)
{
    hantek_zero_measurement_t measurement;

    uint8_t data[] = {
        0,   100, 120, 140,
        90,  102, 255, 142
    };

    hantek_frame_t frame = make_frame(
        data, sizeof(data), 2, 0x0F, 4);

    hantek_zero_measurement_init(&measurement);

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, &frame) == HANTEK_OK);

    CHECK(measurement.channels[0].saturated);
    CHECK(!measurement.channels[1].saturated);
    CHECK(measurement.channels[2].saturated);
    CHECK(!measurement.channels[3].saturated);

    double correction;

    CHECK(hantek_zero_measurement_get_correction(
        &measurement, 0, &correction)
        == HANTEK_ERR_BAD_CALIBRATION);

    CHECK(hantek_zero_measurement_get_correction(
        &measurement, 2, &correction)
        == HANTEK_ERR_BAD_CALIBRATION);

    CHECK(hantek_zero_measurement_get_correction(
        &measurement, 1, &correction)
        == HANTEK_OK);

    CHECK_DOUBLE(correction, -27.0);

    CHECK(hantek_zero_measurement_get_correction(
        &measurement, 3, &correction)
        == HANTEK_OK);

    CHECK_DOUBLE(correction, 13.0);

    printf("test_saturation: PASS\n");
}


static void test_skip_samples(void)
{
    hantek_zero_measurement_t measurement;

    uint8_t data[] = {
        0, 255, 90, 92
    };

    hantek_frame_t frame = make_frame(
        data, sizeof(data), 2, 0x01, 1);

    frame.skip_samples = 2;

    hantek_zero_measurement_init(&measurement);

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, &frame) == HANTEK_OK);

    const hantek_zero_channel_measurement_t *ch =
        &measurement.channels[0];

    CHECK(ch->samples.count == 2);
    CHECK(!ch->saturated);

    CHECK_DOUBLE(ch->samples.mean, 91.0);

    printf("test_skip_samples: PASS\n");
}


static void test_sparse_channels(void)
{
    hantek_zero_measurement_t measurement;

    /* CH1 and CH3 are enabled. */

    uint8_t data[] = {
        90, 120,
        92, 124
    };

    hantek_frame_t frame = make_frame(
        data, sizeof(data), 2, 0x05, 2);

    hantek_zero_measurement_init(&measurement);

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, &frame) == HANTEK_OK);

    CHECK_DOUBLE(
        measurement.channels[0].samples.mean,
        91.0);

    CHECK_DOUBLE(
        measurement.channels[2].samples.mean,
        122.0);

    CHECK(measurement.channels[1].samples.count
        == 0);

    CHECK(measurement.channels[3].samples.count
        == 0);

    double correction;

    CHECK(hantek_zero_measurement_get_correction(
        &measurement, 1, &correction)
        == HANTEK_ERR_INVALID_STATE);

    printf("test_sparse_channels: PASS\n");
}


static void test_configuration_change(void)
{
    hantek_zero_measurement_t measurement;

    uint8_t data[] = {
        90, 92
    };

    hantek_frame_t frame = make_frame(
        data, sizeof(data), 2, 0x01, 1);

    hantek_zero_measurement_init(&measurement);

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, &frame) == HANTEK_OK);

    frame.channel_mask = 0x02;

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, &frame)
        == HANTEK_ERR_INVALID_PARAMETER);

    frame.channel_mask = 0x01;

    frame.scaling[0].zero_code = 130.0;

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, &frame)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(measurement.frame_count == 1);

    CHECK(measurement.channels[0].samples.count
        == 2);

    CHECK_DOUBLE(
        measurement.channels[0].samples.mean,
        91.0);

    CHECK_DOUBLE(
        measurement.channels[0].static_zero,
        128.0);

    printf("test_configuration_change: PASS\n");
}


static void test_transactional_failure(void)
{
    hantek_zero_measurement_t measurement;

    uint8_t data[] = {
        90, 100, 120, 140,
        92, 102, 122, 142
    };

    hantek_frame_t frame = make_frame(
        data, sizeof(data), 2, 0x0F, 4);

    hantek_zero_measurement_init(&measurement);

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, &frame) == HANTEK_OK);

    /*
     * Remove the last byte.
     * CH1, CH2 and CH3 can still be processed,
     * but processing CH4 must fail.
     */

    frame.data_len--;

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, &frame) != HANTEK_OK);

    CHECK(measurement.frame_count == 1);

    const double expected_means[] = {
        91.0, 101.0, 121.0, 141.0
    };

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        CHECK(measurement.channels[ch].samples.count
            == 2);

        CHECK(measurement.channels[ch].frame_means.count
            == 1);

        CHECK_DOUBLE(
            measurement.channels[ch].samples.mean,
            expected_means[ch]);
    }

    printf("test_transactional_failure: PASS\n");
}


static void test_invalid_parameters(void)
{
    hantek_zero_measurement_t measurement;

    uint8_t data[] = {
        90, 92
    };

    hantek_frame_t frame = make_frame(
        data, sizeof(data), 2, 0x01, 1);

    hantek_zero_measurement_init(&measurement);

    CHECK(hantek_zero_measurement_add_frame(
        NULL, &frame)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, NULL)
        == HANTEK_ERR_INVALID_PARAMETER);

    frame.sample_count = 0;

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, &frame)
        == HANTEK_ERR_INVALID_PARAMETER);

    frame.sample_count = 2;
    frame.channel_mask = 0;

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, &frame)
        == HANTEK_ERR_INVALID_PARAMETER);

    frame.channel_mask = 0x10;

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, &frame)
        == HANTEK_ERR_INVALID_PARAMETER);

    frame.channel_mask = 0x01;
    frame.scaling[0].zero_code = NAN;

    CHECK(hantek_zero_measurement_add_frame(
        &measurement, &frame)
        == HANTEK_ERR_BAD_CALIBRATION);

    CHECK(measurement.frame_count == 0);

    double correction;

    CHECK(hantek_zero_measurement_get_correction(
        &measurement, HANTEK_MAX_CHANNELS,
        &correction)
        == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(hantek_zero_measurement_get_correction(
        &measurement, 0, NULL)
        == HANTEK_ERR_INVALID_PARAMETER);

    printf("test_invalid_parameters: PASS\n");
}


int main(void)
{
    test_init();
    test_single_channel();
    test_four_channels();
    test_multiple_frames();
    test_unequal_frame_lengths();
    test_saturation();
    test_skip_samples();
    test_sparse_channels();
    test_configuration_change();
    test_transactional_failure();
    test_invalid_parameters();

    printf("\nAll zero measurement tests passed\n");

    printf("Measurement structure size: %zu bytes\n",
        sizeof(hantek_zero_measurement_t));

    return EXIT_SUCCESS;
}
