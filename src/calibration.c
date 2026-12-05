
#include <math.h>

#include "calibration.h"
#include "hantek_error.h"


static inline uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)p[0] |
           ((uint16_t)p[1] << 8);
}


/* ---------------------------------------------------------
 * Read factory calibration
 * --------------------------------------------------------- */

int hantek_calibration_read(
    hantek_protocol_t *proto,
    hantek_calibration_t *cal)
{
    if (!proto || !cal)
        return HANTEK_ERR_INVALID_PARAMETER;

    uint8_t raw[HANTEK_CAL_WORDS * 2];

    int ret = proto->transport.ops->control_in(
        proto->transport.ctx,
        HANTEK_REQ_AREA,
        HANTEK_AREA_CALIBRATION,
        raw,
        sizeof(raw)
    );

    if (ret < 0)
        return ret;

    if ((size_t)ret != sizeof(raw))
        return HANTEK_ERR_PROTOCOL;

    for (size_t i = 0; i < HANTEK_CAL_WORDS; i++) {
        cal->words[i] = read_le16(&raw[2 * i]);
    }

    if (cal->words[HANTEK_CAL_WORDS - 1] !=
        HANTEK_CAL_FLAG)
        return HANTEK_ERR_BAD_CALIBRATION;

    return HANTEK_OK;
}


/* ---------------------------------------------------------
 * Default amplitude calibration
 * --------------------------------------------------------- */

void hantek_amp_calibration_default(
    hantek_amp_calibration_t *cal)
{
    if (!cal)
        return;

    for (size_t i = 0; i < HANTEK_AMP_WORDS; i++) {
        cal->words[i] = HANTEK_AMP_UNITY;
    }

    cal->words[HANTEK_AMP_WORDS] = 0;
    cal->valid = false;
}


/* ---------------------------------------------------------
 * Read amplitude calibration
 * --------------------------------------------------------- */

int hantek_amp_calibration_read(
    hantek_protocol_t *proto,
    hantek_amp_calibration_t *cal)
{
    if (!proto || !cal)
        return HANTEK_ERR_INVALID_PARAMETER;

    hantek_amp_calibration_default(cal);

    uint8_t raw[(HANTEK_AMP_WORDS + 1) * 2];

    int ret = proto->transport.ops->control_in(
        proto->transport.ctx,
        HANTEK_REQ_AREA,
        HANTEK_AREA_AMPLITUDE,
        raw,
        sizeof(raw)
    );

    if (ret < 0)
        return ret;

    if ((size_t)ret != sizeof(raw))
        return HANTEK_ERR_PROTOCOL;

    uint16_t flag = read_le16(
        &raw[HANTEK_AMP_WORDS * 2]
    );

    cal->words[HANTEK_AMP_WORDS] = flag;

    if (flag != HANTEK_AMP_FLAG)
        return HANTEK_ERR_BAD_CALIBRATION;

    for (size_t i = 0; i < HANTEK_AMP_WORDS; i++) {
        cal->words[i] = read_le16(&raw[2 * i]);
    }

    cal->valid = true;

    return HANTEK_OK;
}


/* ---------------------------------------------------------
 * Validate calibration lookup parameters
 * --------------------------------------------------------- */

static bool valid_parameters(
    unsigned ch,
    uint8_t v,
    uint8_t k)
{
    return ch < 4 &&
           v < 12 &&
           (k == 1 || k == 2 || k == 4);
}


/* ---------------------------------------------------------
 * Calculate vertical position word
 * --------------------------------------------------------- */

int hantek_calibration_position_word(
    const hantek_calibration_t *cal,
    unsigned ch,
    uint8_t v,
    uint8_t k,
    uint8_t position,
    uint16_t *word)
{
    if (!cal || !word ||
        !valid_parameters(ch, v, k))
        return HANTEK_ERR_INVALID_PARAMETER;

    if (cal->words[HANTEK_CAL_WORDS - 1] !=
        HANTEK_CAL_FLAG)
        return HANTEK_ERR_BAD_CALIBRATION;

    unsigned row;

    if (v <= 5)
        row = 5;
    else if (v <= 8)
        row = 8;
    else
        row = 11;

    unsigned m;

    switch (k) {
        case 4: m = 4; break;
        case 2: m = 2; break;
        default: m = 0; break;
    }

    size_t idx = m + 12 * (12 * ch + row);

    int64_t a = cal->words[idx];
    int64_t b = cal->words[idx + 1];

    int64_t lo;
    int64_t hi;

    if (v == 5 || v == 8 || v == 11) {

        lo = a;
        hi = b;

    } else {

        int64_t avg = (a + b + 1) >> 1;

        double mul;

        switch (v) {
            case 0: mul = 0.02; break;
            case 1: mul = 0.05; break;
            case 2: mul = 0.1;  break;
            default: mul = 0.2; break;
        }

        int64_t d = (int64_t)floor(
            (double)(b - avg) * mul + 0.5
        );

        lo = avg - d;
        hi = avg + d;
    }

    int64_t result = (int64_t)(
        (double)(hi - lo) *
        (double)position / 255.0 +
        (double)lo
    );

    *word = (uint16_t)result;

    return HANTEK_OK;
}


/* ---------------------------------------------------------
 * Read amplitude correction trim
 * --------------------------------------------------------- */

int hantek_amp_calibration_trim(
    const hantek_amp_calibration_t *cal,
    unsigned ch,
    uint8_t v,
    uint8_t k,
    uint16_t *trim)
{
    if (!cal || !trim ||
        !valid_parameters(ch, v, k))
        return HANTEK_ERR_INVALID_PARAMETER;

    if (!cal->valid) {
        *trim = HANTEK_AMP_UNITY;
        return HANTEK_OK;
    }

    unsigned row;

    if (v <= 5)
        row = 5;
    else if (v <= 8)
        row = 7;
    else
        row = 9;

    unsigned slot;

    switch (k) {
        case 1: slot = 0; break;
        case 2: slot = 1; break;
        default: slot = 2; break;
    }

    size_t idx = (ch * 12 + row) * 6 + slot;

    *trim = cal->words[idx];

    return HANTEK_OK;
}


int hantek_amp_calibration_apply(
    hantek_protocol_t *proto,
    const hantek_amp_calibration_t *cal,
    const hantek_config_t *cfg)
{
    if (!proto || !cal)
        return HANTEK_ERR_INVALID_PARAMETER;

    int ret = hantek_config_validate(cfg);

    if (ret < 0)
        return ret;

    uint8_t k = hantek_config_channel_mode(cfg);

    unsigned enabled[4];
    unsigned n = 0;

    uint16_t trims[4];
    uint8_t positions[4];

    for (unsigned i = 0; i < 4; i++) {
        if (cfg->channels[i].enabled)
            enabled[n++] = i;
    }

    if (k == 1 || k == 2) {

        unsigned f = enabled[0];
        unsigned s = n > 1 ? enabled[1] : f;

        uint16_t trim;

        ret = hantek_amp_calibration_trim(
            cal,
            f,
            cfg->channels[f].vdiv,
            k,
            &trim
        );

        if (ret < 0)
            return ret;

        for (unsigned i = 0; i < 4; i++) {

            trims[i] = trim;

            if (k == 1 || i < 2)
                positions[i] =
                    cfg->channels[f].position;
            else
                positions[i] =
                    cfg->channels[s].position;
        }

    } else {

        for (unsigned i = 0; i < 4; i++) {

            ret = hantek_amp_calibration_trim(
                cal,
                i,
                cfg->channels[i].vdiv,
                k,
                &trims[i]
            );

            if (ret < 0)
                return ret;

            positions[i] =
                cfg->channels[i].position;
        }
    }

    uint8_t command[26] = {0};

    command[0] = 0x1E;

    for (unsigned i = 0; i < 4; i++) {

        unsigned offset = 2 + 2 * i;

        command[offset] =
            (uint8_t)trims[i];

        command[offset + 1] =
            (uint8_t)(trims[i] >> 8);

        if (trims[i] == HANTEK_AMP_UNITY)
            continue;

        double scaled = trunc(
            ((double)positions[i] - 128.0)
            * 0.78125 + 128.5
        );

        int64_t g = (int64_t)trunc(
            scaled *
            (1024.0 - (double)trims[i])
            + 0.5
        );

        if (g < 0)
            g += 0x2000000LL;

        uint32_t correction = (uint32_t)g;

        offset = 10 + 4 * i;

        for (unsigned j = 0; j < 4; j++) {
            command[offset + j] =
                (uint8_t)(correction >> (8 * j));
        }
    }

    return hantek_protocol_send(
        proto,
        command,
        sizeof(command)
    );
}


