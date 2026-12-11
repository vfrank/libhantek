#ifndef HANTEK_TYPES_H
#define HANTEK_TYPES_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* Device capabilities */

#define HANTEK_MAX_CHANNELS   4
#define HANTEK_BUFFER_LEN     4096
#define HANTEK_TIMEBASE_COUNT 36

#define HANTEK_MAX_FRAME_BYTES \
    (HANTEK_BUFFER_LEN * HANTEK_MAX_CHANNELS)

#define HANTEK_INFO_LEN 71

/* Vertical configuration */

typedef enum {
    HANTEK_VDIV_2MV = 0,
    HANTEK_VDIV_5MV,
    HANTEK_VDIV_10MV,
    HANTEK_VDIV_20MV,
    HANTEK_VDIV_50MV,
    HANTEK_VDIV_100MV,
    HANTEK_VDIV_200MV,
    HANTEK_VDIV_500MV,
    HANTEK_VDIV_1V,
    HANTEK_VDIV_2V,
    HANTEK_VDIV_5V,
    HANTEK_VDIV_10V
} hantek_vdiv_t;


typedef enum {
    HANTEK_COUPLING_DC,
    HANTEK_COUPLING_AC
} hantek_coupling_t;


/* Trigger configuration */

typedef enum {
    HANTEK_TRIGGER_AUTO,
    HANTEK_TRIGGER_NORMAL
} hantek_trigger_sweep_t;


typedef enum {
    HANTEK_TRIGGER_RISING,
    HANTEK_TRIGGER_FALLING
} hantek_trigger_slope_t;


/* Channel configuration */

typedef struct {
    bool enabled;
    hantek_vdiv_t vdiv;
    hantek_coupling_t coupling;
    bool bandwidth_limit;
    uint8_t position;
} hantek_channel_config_t;


/* Trigger configuration */

typedef struct {
    uint8_t source;
    uint8_t level;

    hantek_trigger_sweep_t sweep;
    hantek_trigger_slope_t slope;

    double horizontal_position_percent;
} hantek_trigger_config_t;


/* Complete acquisition configuration */

typedef struct {
    hantek_channel_config_t
        channels[HANTEK_MAX_CHANNELS];

    uint8_t timebase;

    hantek_trigger_config_t trigger;

    uint32_t buffer_len;
} hantek_config_t;


/* Device information */

typedef struct {
    uint8_t raw[HANTEK_INFO_LEN];
    size_t raw_len;

    char name[9];
    char pcb_version[7];
    char serial[9];

    uint32_t pcb_revision;
} hantek_device_info_t;


/* Acquired waveform descriptor */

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


#endif /* HANTEK_TYPES_H */
