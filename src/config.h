
#ifndef HANTEK_CONFIG_H
#define HANTEK_CONFIG_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define HANTEK_MAX_CHANNELS 4
#define HANTEK_BUFFER_LEN   4096
#define HANTEK_TIMEBASE_COUNT 36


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


typedef enum {
    HANTEK_TRIGGER_AUTO,
    HANTEK_TRIGGER_NORMAL
} hantek_trigger_sweep_t;


typedef enum {
    HANTEK_TRIGGER_RISING,
    HANTEK_TRIGGER_FALLING
} hantek_trigger_slope_t;


typedef struct {
    bool enabled;
    hantek_vdiv_t vdiv;
    hantek_coupling_t coupling;
    bool bandwidth_limit;
    uint8_t position;
} hantek_channel_config_t;


typedef struct {
    uint8_t source;
    uint8_t level;

    hantek_trigger_sweep_t sweep;
    hantek_trigger_slope_t slope;

    double horizontal_position_percent;
} hantek_trigger_config_t;


typedef struct {
    hantek_channel_config_t
        channels[HANTEK_MAX_CHANNELS];

    uint8_t timebase;

    hantek_trigger_config_t trigger;

    uint32_t buffer_len;
} hantek_config_t;


uint8_t hantek_config_channel_mask(
    const hantek_config_t *cfg
);

unsigned hantek_config_enabled_count(
    const hantek_config_t *cfg
);

int hantek_config_validate(
    const hantek_config_t *cfg
);

uint8_t hantek_config_channel_mode(
    const hantek_config_t *cfg
);

double hantek_timebase_ns_per_div(
    uint8_t timebase
);

double hantek_config_sample_interval_ns(
    const hantek_config_t *cfg
);

#endif
