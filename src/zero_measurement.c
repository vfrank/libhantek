#include <stddef.h>
#include <limits.h>
#include <math.h>

#include "zero_measurement.h"
#include "acquisition.h"
#include "hantek_error.h"


void hantek_zero_measurement_init(
    hantek_zero_measurement_t *measurement)
{
    if (measurement == NULL)
        return;

    *measurement = (hantek_zero_measurement_t){0};
}


int hantek_zero_measurement_add_frame(
    hantek_zero_measurement_t *measurement,
    const hantek_frame_t *frame)
{
    if (measurement == NULL ||
        frame == NULL ||
        frame->data == NULL ||
        frame->sample_count == 0 ||
        frame->channel_mask == 0 ||
        (frame->channel_mask & ~0x0Fu) != 0)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (measurement->frame_count == UINT_MAX)
        return HANTEK_ERR_OVERRUN;

    if (measurement->frame_count != 0 &&
        measurement->channel_mask != frame->channel_mask)
        return HANTEK_ERR_INVALID_PARAMETER;

    /*
     * Work with a temporary copy.
     * Commit only after processing the entire frame.
     */

    hantek_zero_measurement_t next = *measurement;

    next.channel_mask = frame->channel_mask;

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS;
         ch++) {

        if (!(frame->channel_mask & (1u << ch)))
            continue;

        hantek_zero_channel_measurement_t *result =
            &next.channels[ch];

        double static_zero =
            frame->scaling[ch].zero_code;

        if (!isfinite(static_zero))
            return HANTEK_ERR_BAD_CALIBRATION;

        if (next.frame_count == 0) {

            result->static_zero = static_zero;

        } else if (
            result->static_zero != static_zero) {

            return HANTEK_ERR_INVALID_PARAMETER;
        }

        hantek_statistics_t current_frame;

        hantek_statistics_init(&current_frame);

        for (uint32_t i = 0;
             i < frame->sample_count;
             i++) {

            uint8_t sample;

            int rc = hantek_frame_get_sample(
                frame, ch, i, &sample);

            if (rc != HANTEK_OK)
                return rc;

            if (sample == 0 || sample == 255)
                result->saturated = true;

            rc = hantek_statistics_add(
                &current_frame, sample);

            if (rc != HANTEK_OK)
                return rc;

            rc = hantek_statistics_add(
                &result->samples, sample);

            if (rc != HANTEK_OK)
                return rc;
        }

        int rc = hantek_statistics_add(
            &result->frame_means,
            current_frame.mean);

        if (rc != HANTEK_OK)
            return rc;
    }

    next.frame_count++;

    *measurement = next;

    return HANTEK_OK;
}


int hantek_zero_measurement_get_correction(
    const hantek_zero_measurement_t *measurement,
    unsigned channel,
    double *correction)
{
    if (measurement == NULL ||
        correction == NULL ||
        channel >= HANTEK_MAX_CHANNELS)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (measurement->frame_count == 0 ||
        !(measurement->channel_mask & (1u << channel)))
        return HANTEK_ERR_INVALID_STATE;

    const hantek_zero_channel_measurement_t *result =
        &measurement->channels[channel];

    if (result->saturated ||
        result->samples.count == 0)
        return HANTEK_ERR_BAD_CALIBRATION;

    double value =
        result->samples.mean -
        result->static_zero;

    if (!isfinite(value) || fabs(value) > 255.0)
        return HANTEK_ERR_BAD_CALIBRATION;

    *correction = value;

    return HANTEK_OK;
}
