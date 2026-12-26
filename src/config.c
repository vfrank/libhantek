
#include "hantek.h"
#include "config.h"
#include "hantek_error.h"

int hantek_config_default( hantek_config_t *config)
{
    if (config == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    *config = (hantek_config_t){0};

    config->timebase = 15;
    config->buffer_len = HANTEK_BUFFER_LEN;

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS;
         ch++) {

        config->channels[ch] =
            (hantek_channel_config_t) {
                .enabled = (ch == 0),
                .vdiv = HANTEK_VDIV_1V,
                .coupling = HANTEK_COUPLING_DC,
                .bandwidth_limit = false,
                .position = 128
            };
    }

    config->trigger = (hantek_trigger_config_t) {
        .source = 0,
        .level = 128,
        .sweep = HANTEK_TRIGGER_AUTO,
        .slope = HANTEK_TRIGGER_RISING,
        .horizontal_position_percent = 50.0
    };

    return HANTEK_OK;
}

uint8_t hantek_config_channel_mask(
    const hantek_config_t *cfg)
{
    uint8_t mask = 0;

    for (unsigned i = 0;
         i < HANTEK_MAX_CHANNELS;
         i++) {

        if (cfg->channels[i].enabled)
            mask |= (uint8_t)(1u << i);
    }

    return mask;
}


unsigned hantek_config_enabled_count(
    const hantek_config_t *cfg)
{
    unsigned count = 0;

    for (unsigned i = 0;
         i < HANTEK_MAX_CHANNELS;
         i++) {

        if (cfg->channels[i].enabled)
            count++;
    }

    return count;
}


int hantek_config_validate(
    const hantek_config_t *cfg)
{
    if (!cfg)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (hantek_config_enabled_count(cfg) == 0)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (cfg->trigger.source >= HANTEK_MAX_CHANNELS)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (!cfg->channels[cfg->trigger.source].enabled)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (cfg->trigger.level > HANTEK_TRIGGER_LEVEL_MAX)
        return HANTEK_ERR_INVALID_PARAMETER;

    double hpos =
        cfg->trigger.horizontal_position_percent;

    if (!(hpos >= 0.0 && hpos <= 100.0))
        return HANTEK_ERR_INVALID_PARAMETER;

    if (cfg->buffer_len != HANTEK_BUFFER_LEN)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (cfg->timebase >= HANTEK_TIMEBASE_COUNT)
       return HANTEK_ERR_INVALID_PARAMETER;

    for (unsigned i = 0;
         i < HANTEK_MAX_CHANNELS;
         i++) {

        const hantek_channel_config_t *ch =
            &cfg->channels[i];

        if ((unsigned)ch->vdiv > HANTEK_VDIV_10V)
            return HANTEK_ERR_INVALID_PARAMETER;

        if (ch->coupling != HANTEK_COUPLING_DC &&
            ch->coupling != HANTEK_COUPLING_AC)
            return HANTEK_ERR_INVALID_PARAMETER;
    }

    if (cfg->trigger.sweep != HANTEK_TRIGGER_AUTO &&
        cfg->trigger.sweep != HANTEK_TRIGGER_NORMAL)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (cfg->trigger.slope != HANTEK_TRIGGER_RISING &&
        cfg->trigger.slope != HANTEK_TRIGGER_FALLING)
        return HANTEK_ERR_INVALID_PARAMETER;

    return HANTEK_OK;
}

uint8_t hantek_config_channel_mode(
    const hantek_config_t *cfg)
{
    unsigned n = hantek_config_enabled_count(cfg);
    uint8_t t = cfg->timebase;

    switch (n) {
        case 0:
            return 0;

        case 1:
            if (t < 7)
                return 1;

            if (t == 7)
                return 2;

            return 4;

        case 2:
            return t > 7 ? 4 : 2;

        default:
            return 4;
    }
}

double hantek_timebase_ns_per_div(
    uint8_t timebase)
{
    static const uint64_t base[3] = {
        2, 5, 10
    };

    if (timebase >= HANTEK_TIMEBASE_COUNT)
        return 0.0;

    unsigned k = timebase / 3;
    unsigned r = timebase % 3;

    uint64_t ns = base[r];

    for (unsigned i = 0; i < k; i++)
        ns *= 10;

    return (double)ns;
}


double hantek_config_sample_interval_ns(
    const hantek_config_t *cfg)
{
    if (!cfg ||
        cfg->timebase >= HANTEK_TIMEBASE_COUNT)
        return 0.0;

    uint8_t k = hantek_config_channel_mode(cfg);

    if (k == 0)
        return 0.0;

    if (cfg->timebase <= 7)
        return (double)k;

    return hantek_timebase_ns_per_div(
        cfg->timebase
    ) / 250.0;
}
