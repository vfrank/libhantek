#ifndef HANTEK_CONFIG_H
#define HANTEK_CONFIG_H

#include "hantek_types.h"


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

#endif /* HANTEK_CONFIG_H */
