#ifndef HANTEK_PROTOCOL_H
#define HANTEK_PROTOCOL_H

#include "transport.h"
#include "config.h"

#define HANTEK_REQ_PREAMBLE       0xB3
#define HANTEK_REQ_READY          0xB2
#define HANTEK_REQ_AREA           0xA2
#define HANTEK_REQ_DRIVER_VERSION 0xE3

#define HANTEK_AREA_INFO          0x1580
#define HANTEK_AREA_CALIBRATION   0x1600
#define HANTEK_AREA_AMPLITUDE     0x1B00
#define HANTEK_AREA_DRIVER_VERSION 0x15F0

#define HANTEK_INFO_LEN           71
#define HANTEK_CAL_WORDS          577
#define HANTEK_AMP_WORDS          288

#define HANTEK_CAL_FLAG           0xFBCF
#define HANTEK_AMP_FLAG           0xFACF
#define HANTEK_AMP_UNITY          0x0400

#define HANTEK_PACKET_HS          512
#define HANTEK_PACKET_FS          64

#define HANTEK_STATE_TRIGGERED  0x0001
#define HANTEK_STATE_DATA_READY 0x0002

#define HANTEK_DRIVER_VERSION_LEN 9

typedef struct {
    transport_t transport;
    size_t packet_size;
} hantek_protocol_t;

typedef struct {
    uint8_t raw[HANTEK_INFO_LEN];
    size_t raw_len;

    char name[9];
    char pcb_version[7];
    char serial[9];

    uint32_t pcb_revision;

} hantek_device_info_t;

typedef enum {
    HANTEK_SPI_SHIFT_REGISTERS = 0x01,
    HANTEK_SPI_PLL             = 0x02,
    HANTEK_SPI_ADC             = 0x04
} hantek_spi_chip_t;


int hantek_protocol_init(
    hantek_protocol_t *proto,
    transport_t transport
);

int hantek_protocol_send(
    hantek_protocol_t *proto,
    const uint8_t *data,
    size_t len
);

int hantek_protocol_recv(
    hantek_protocol_t *proto,
    uint8_t *data,
    size_t len
);

int hantek_protocol_query(
    hantek_protocol_t *proto,
    const uint8_t *command,
    size_t command_len,
    uint8_t *response,
    size_t response_capacity
);

int hantek_protocol_reset(
    hantek_protocol_t *proto,
    uint16_t *fpga_version
);

int hantek_protocol_get_state(
    hantek_protocol_t *proto,
    uint16_t *state
);

int hantek_protocol_read_info(
    hantek_protocol_t *proto,
    hantek_device_info_t *info
);

int hantek_protocol_read_driver_version(
    hantek_protocol_t *proto,
    char version[HANTEK_DRIVER_VERSION_LEN]
);

int hantek_protocol_spi_write(
    hantek_protocol_t *proto,
    hantek_spi_chip_t chip,
    uint8_t reg,
    uint16_t value
);

int hantek_protocol_set_timebase(
    hantek_protocol_t *proto,
    uint8_t timebase
);

int hantek_protocol_set_trigger_source(
    hantek_protocol_t *proto,
    const hantek_config_t *cfg,
    bool peak
);

int hantek_protocol_set_trigger_level(
    hantek_protocol_t *proto,
    uint8_t level
);

int hantek_protocol_set_trigger_edge(
    hantek_protocol_t *proto,
    hantek_trigger_slope_t slope
);

uint32_t hantek_protocol_pre_trigger_samples(
    uint32_t buffer_len,
    double percent
);

int hantek_protocol_set_horizontal(
    hantek_protocol_t *proto,
    double interval_ns,
    uint32_t buffer_len,
    double percent,
    uint16_t fpga_version
);

int hantek_protocol_set_channel_position(
    hantek_protocol_t *proto,
    unsigned ch,
    uint16_t word
);

typedef struct {
    uint16_t trigger_address;
    uint16_t end_address;
} hantek_buffer_status_t;


int hantek_protocol_start(
    hantek_protocol_t *proto,
    hantek_trigger_sweep_t sweep
);

int hantek_protocol_stop(
    hantek_protocol_t *proto
);

int hantek_protocol_get_buffer_status(
    hantek_protocol_t *proto,
    hantek_buffer_status_t *status
);

int hantek_protocol_set_read_address(
    hantek_protocol_t *proto,
    uint16_t address
);

int hantek_protocol_readback(
    hantek_protocol_t *proto,
    uint32_t bytes
);

#endif
