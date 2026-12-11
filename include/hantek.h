#ifndef HANTEK_H
#define HANTEK_H

#include "hantek_types.h"
#include "hantek_error.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque device context */

typedef struct hantek_device hantek_device_t;


/* Object lifecycle */

int hantek_create(
    hantek_device_t **device
);

void hantek_destroy(
    hantek_device_t *device
);

/* Hardware lifecycle */

int hantek_open(
    hantek_device_t *device
);

void hantek_close(
    hantek_device_t *device
);

/* Device information */

int hantek_get_info(
    const hantek_device_t *device,
    hantek_device_info_t *info
);


/* Device configuration */

int hantek_configure(
    hantek_device_t *device,
    const hantek_config_t *config
);


int hantek_get_config(
    const hantek_device_t *device,
    hantek_config_t *config
);

/* Configuration initialization */

int hantek_config_default(
    hantek_config_t *config
);


/* Waveform acquisition */

int hantek_capture(
    hantek_device_t *device,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_frame_t *frame
);


/* Waveform access */

int hantek_frame_get_sample(
    const hantek_frame_t *frame,
    unsigned channel,
    uint32_t index,
    uint8_t *sample
);

#ifdef __cplusplus
}
#endif

#endif /* HANTEK_H */
