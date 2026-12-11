#ifndef HANTEK_ACQUISITION_H
#define HANTEK_ACQUISITION_H

#include "hantek_types.h"
#include "protocol.h"
#include "config.h"

#define HANTEK_STALE_FRAMES      16
#define HANTEK_POLL_INTERVAL_MS  20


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

#endif /* HANTEK_ACQUISITION_H */
