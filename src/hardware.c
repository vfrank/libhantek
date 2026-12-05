
#include "hardware.h"
#include "hantek_error.h"
#include "config.h"

#define ADC_REGISTER_COUNT 5

typedef struct {
    hantek_spi_chip_t chip;
    uint8_t reg;
    uint16_t value;
    uint32_t delay_ms;
} spi_init_entry_t;


typedef struct {
    uint8_t reg;
    uint16_t value;
} adc_register_t;


static const uint8_t adc_gain_table[12] = {
    0xD, 0xA, 0x7,
    0x5, 0x2, 0x0,
    0x5, 0x2, 0x0,
    0x5, 0x2, 0x0
};


static const spi_init_entry_t init_sequence[] = {

    { HANTEK_SPI_ADC, 0x12, 0x4777,  2 },
    { HANTEK_SPI_ADC, 0x33, 0x0003,  2 },

    { HANTEK_SPI_PLL, 0x30, 0x0065,  2 },
    { HANTEK_SPI_PLL, 0x0F, 0xF128,  2 },
    { HANTEK_SPI_PLL, 0x01, 0x3812, 15 }
};


static uint16_t adc_gain_register(
    uint32_t pcb_revision,
    uint8_t k)
{
    if (pcb_revision == 105) {

        switch (k) {
            case 4: return 0x37;
            case 2: return 0x0A;
            default: return 0x00;
        }
    }

    if (pcb_revision == 106)
        return 0x3F;

    switch (k) {
        case 4: return 0x3F;
        case 2: return 0x30;
        default: return 0x19;
    }
}


static void adc_register_writes(
    const hantek_config_t *cfg,
    adc_register_t out[ADC_REGISTER_COUNT])
{
    uint8_t mask = hantek_config_channel_mask(cfg);
    uint8_t mode = hantek_config_channel_mode(cfg);

    uint8_t g[4];
    unsigned enabled[4];
    unsigned n = 0;

    for (unsigned i = 0; i < 4; i++) {

        g[i] = adc_gain_table[cfg->channels[i].vdiv];

        if (cfg->channels[i].enabled)
            enabled[n++] = i;
    }

    uint16_t word =
        ((uint16_t)g[3] << 12) |
        ((uint16_t)g[2] << 8)  |
        ((uint16_t)g[1] << 4)  |
        ((uint16_t)g[0]);

    uint16_t r31 = 0x0204;
    uint16_t r3a = 0x0810;
    uint16_t r3b = 0x0204;

    if (mode == 1) {

        r31 = 0x0001;
        word = g[enabled[0]] * 0x1111u;

        static const uint16_t routing[4] = {
            0x1010,
            0x0808,
            0x0404,
            0x0202
        };

        r3a = routing[enabled[0]];
        r3b = r3a;

    } else if (mode == 2 && n == 1) {

        r31 = 0x0102;
        word = g[enabled[0]] * 0x1111u;

        switch (mask) {
            case 1:
                r3a = 0x1010;
                r3b = 0x0808;
                break;

            case 2:
                r3a = 0x0404;
                r3b = 0x0808;
                break;

            case 4:
                r3a = 0x0404;
                r3b = 0x0202;
                break;

            default:
                r3a = 0x1010;
                r3b = 0x0202;
                break;
        }

    } else if (mode == 2 && n == 2) {

        r31 = 0x0102;

        word =
            (g[enabled[0]] * 0x11u) |
            ((g[enabled[1]] * 0x11u) << 8);

        switch (mask) {
            case 3:
                r3a = 0x1010;
                r3b = 0x0808;
                break;

            case 5:
                r3a = 0x1010;
                r3b = 0x0404;
                break;

            case 6:
                r3a = 0x0808;
                r3b = 0x0404;
                break;

            case 9:
                r3a = 0x1010;
                r3b = 0x0202;
                break;

            case 10:
                r3a = 0x0808;
                r3b = 0x0202;
                break;

            default:
                r3a = 0x0404;
                r3b = 0x0202;
                break;
        }
    }

    out[0] = (adc_register_t){0x3A, r3a};
    out[1] = (adc_register_t){0x3B, r3b};
    out[2] = (adc_register_t){0x0F, 0x0000};
    out[3] = (adc_register_t){0x31, r31};

    if (mode == 4) {

        out[4] = (adc_register_t){0x2A, word};

    } else {

        uint8_t lo = (uint8_t)word;
        uint8_t hi = (uint8_t)(word >> 8);

        uint8_t d0 = ((hi ^ lo) & 0x0F) ^ hi;
        uint8_t d1 = lo & 0x0F;

        uint16_t value =
            (uint16_t)d0 |
            ((uint16_t)d1 << 8);

        out[4] = (adc_register_t){0x2B, value};
    }
}


static int write_adc_registers(
    hantek_protocol_t *proto,
    const hantek_config_t *cfg)
{
    adc_register_t regs[ADC_REGISTER_COUNT];

    adc_register_writes(cfg, regs);

    for (size_t i = 0; i < ADC_REGISTER_COUNT; i++) {

        int ret = hantek_protocol_spi_write(
            proto,
            HANTEK_SPI_ADC,
            regs[i].reg,
            regs[i].value
        );

        if (ret < 0)
            return ret;

        proto->transport.ops->delay(
            proto->transport.ctx,
            3
        );
    }

    return HANTEK_OK;
}


static void encode_relays(
    const hantek_config_t *cfg,
    uint8_t first[8],
    uint8_t second[8])
{
    first[0] = second[0] = 0x08;
    first[1] = second[1] = 0x00;

    for (unsigned i = 0; i < 4; i++) {

        const hantek_channel_config_t *ch =
            &cfg->channels[i];

        unsigned v = ch->vdiv;

        uint8_t b = 0x02;

        if (ch->bandwidth_limit)
            b |= 0x80;

        b |= v > 8 ? 0x40 : 0x20;
        b |= v > 5 ? 0x10 : 0x08;

        if (ch->coupling == HANTEK_COUPLING_DC)
            b |= 0x04;

        first[i + 2] = b;
        second[i + 2] = b & 0x86;
    }

    first[6] = second[6] = 0x01;
    first[7] = second[7] = 0x00;
}


static int configure_relays(
    hantek_protocol_t *proto,
    const hantek_config_t *cfg)
{
    uint8_t first[8];
    uint8_t second[8];

    encode_relays(cfg, first, second);

    int ret = hantek_protocol_send(
        proto, first, sizeof(first)
    );

    if (ret < 0)
        return ret;

    proto->transport.ops->delay(
        proto->transport.ctx, 4
    );

    ret = hantek_protocol_send(
        proto, second, sizeof(second)
    );

    if (ret < 0)
        return ret;

    proto->transport.ops->delay(
        proto->transport.ctx, 50
    );

    return HANTEK_OK;
}



int hantek_hardware_init(
    hantek_protocol_t *proto)
{
    if (!proto)
        return HANTEK_ERR_INVALID_PARAMETER;

    for (size_t i = 0;
         i < sizeof(init_sequence) /
             sizeof(init_sequence[0]);
         i++) {

        const spi_init_entry_t *entry =
            &init_sequence[i];

        int ret = hantek_protocol_spi_write(
            proto,
            entry->chip,
            entry->reg,
            entry->value
        );

        if (ret < 0)
            return ret;

        proto->transport.ops->delay(
            proto->transport.ctx,
            entry->delay_ms
        );
    }

    return HANTEK_OK;
}

int hantek_hardware_configure(
    hantek_protocol_t *proto,
    const hantek_config_t *cfg,
    const hantek_calibration_t *cal,
    const hantek_amp_calibration_t *amp,
    uint32_t pcb_revision,
    uint16_t fpga_version)
{
    if (!proto || !cal || !amp)
        return HANTEK_ERR_INVALID_PARAMETER;

    int ret = hantek_config_validate(cfg);

    if (ret < 0)
        return ret;

    if (cal->words[HANTEK_CAL_WORDS - 1]
        != HANTEK_CAL_FLAG)
        return HANTEK_ERR_BAD_CALIBRATION;

    uint8_t k =
        hantek_config_channel_mode(cfg);

    double interval =
        hantek_config_sample_interval_ns(cfg);

    /* ADC gain configuration */

    ret = hantek_protocol_spi_write(
        proto,
        HANTEK_SPI_ADC,
        0x55,
        adc_gain_register(pcb_revision, k)
    );

    if (ret < 0)
        return ret;

    ret = write_adc_registers(proto, cfg);

    if (ret < 0)
        return ret;

    /* Timebase */

    ret = hantek_protocol_set_timebase(
        proto,
        cfg->timebase
    );

    if (ret < 0)
        return ret;

    /* Horizontal trigger position */

    ret = hantek_protocol_set_horizontal(
        proto,
        interval,
        cfg->buffer_len,
        cfg->trigger.horizontal_position_percent,
        fpga_version
    );

    if (ret < 0)
        return ret;

    /* Analog input configuration */

    ret = configure_relays(proto, cfg);

    if (ret < 0)
        return ret;

    /* Restore ADC register configuration */

    ret = write_adc_registers(proto, cfg);

    if (ret < 0)
        return ret;

    /* Trigger source and ADC routing */

    ret = hantek_protocol_set_trigger_source(
        proto,
        cfg,
        false
    );

    if (ret < 0)
        return ret;

    /* Vertical position for all channels */

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS;
         ch++) {

        uint16_t word;

        ret = hantek_calibration_position_word(
            cal,
            ch,
            cfg->channels[ch].vdiv,
            k,
            cfg->channels[ch].position,
            &word
        );

        if (ret < 0)
            return ret;

        ret = hantek_protocol_set_channel_position(
            proto,
            ch,
            word
        );

        if (ret < 0)
            return ret;

        proto->transport.ops->delay(
            proto->transport.ctx,
            10
        );
    }

    /* Trigger threshold */

    ret = hantek_protocol_set_trigger_level(
        proto,
        cfg->trigger.level
    );

    if (ret < 0)
        return ret;

    /* Edge trigger mode */

    ret = hantek_protocol_set_trigger_edge(
        proto,
        cfg->trigger.slope
    );

    if (ret < 0)
        return ret;

    /* FPGA amplitude calibration */

    return hantek_amp_calibration_apply(
        proto,
        amp,
        cfg
    );
}


