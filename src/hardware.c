
#include "hardware.h"
#include "hantek_error.h"


typedef struct {
    hantek_spi_chip_t chip;
    uint8_t reg;
    uint16_t value;
    uint32_t delay_ms;
} spi_init_entry_t;


static const spi_init_entry_t init_sequence[] = {

    { HANTEK_SPI_ADC, 0x12, 0x4777,  2 },
    { HANTEK_SPI_ADC, 0x33, 0x0003,  2 },

    { HANTEK_SPI_PLL, 0x30, 0x0065,  2 },
    { HANTEK_SPI_PLL, 0x0F, 0xF128,  2 },
    { HANTEK_SPI_PLL, 0x01, 0x3812, 15 }
};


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

