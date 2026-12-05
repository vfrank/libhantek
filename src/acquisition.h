
#ifndef HANTEK_ACQUISITION_H
#define HANTEK_ACQUISITION_H

#include "protocol.h"
#include "config.h"

#define HANTEK_MAX_FRAME_BYTES \
    (HANTEK_BUFFER_LEN * HANTEK_MAX_CHANNELS)

#define HANTEK_STALE_FRAMES 16
#define HANTEK_POLL_INTERVAL_MS 20

typedef struct {
    uint8_t *data;
    size_t data_len;

    uint8_t channel_mask;
    uint8_t stride;

    uint32_t sample_count;
    uint32_t skip_samples;

    double sample_interval_ns;

    bool triggered;
    uint32_t trigger_sample;

    uint16_t state;
    uint16_t trigger_address;
    uint16_t end_address;
    uint16_t start_address;

} hantek_frame_t;


int hantek_acquisition_capture(
    hantek_protocol_t *proto,
    const hantek_config_t *cfg,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_frame_t *frame
);


int hantek_frame_get_sample(
    const hantek_frame_t *frame,
    unsigned channel,
    uint32_t index,
    uint8_t *sample
);

#endif

