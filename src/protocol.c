
#include "protocol.h"
#include <string.h>
#include "hantek_error.h"


static const uint8_t preamble[] = {
    0x0F, 0x03, 0x03, 0x03,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00
};

static const uint8_t cmd_reset[] = {
    0x0C, 0x00
};


static inline uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)p[0] |
           ((uint16_t)p[1] << 8);
}


/* ---------------------------------------------------------
 * Initialize protocol context
 * --------------------------------------------------------- */

int hantek_protocol_init(
    hantek_protocol_t *proto,
    transport_t transport)
{
    if (!proto || !transport.ops)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (!transport.ops->control_in  ||
        !transport.ops->control_out ||
        !transport.ops->bulk_in     ||
        !transport.ops->bulk_out    ||
        !transport.ops->delay)
        return HANTEK_ERR_INVALID_PARAMETER;

    proto->transport = transport;
    proto->packet_size = HANTEK_PACKET_HS;

    return HANTEK_OK;
}


/* ---------------------------------------------------------
 * Send a bulk command with mandatory preamble
 * --------------------------------------------------------- */

int hantek_protocol_send(
    hantek_protocol_t *proto,
    const uint8_t *data,
    size_t len)
{
    if (!proto || !data || !len)
        return HANTEK_ERR_INVALID_PARAMETER;

    const transport_ops_t *ops = proto->transport.ops;
    void *ctx = proto->transport.ctx;

    uint8_t ready[10];

    /* Step 1: send preamble */

    int ret = ops->control_out(
        ctx,
        HANTEK_REQ_PREAMBLE,
        0,
        preamble,
        sizeof(preamble)
    );

    if (ret < 0)
        return ret;

    /* Step 2: read transfer mode */

    ret = ops->control_in(
        ctx,
        HANTEK_REQ_READY,
        0,
        ready,
        sizeof(ready)
    );

    if (ret < 0)
        return ret;

    proto->packet_size =
        (ret > 0 && ready[0] != 0)
        ? HANTEK_PACKET_HS
        : HANTEK_PACKET_FS;

    /* Step 3: send command */

    return ops->bulk_out(ctx, data, len);
}


/* ---------------------------------------------------------
 * Receive a bulk response
 * --------------------------------------------------------- */

int hantek_protocol_recv(
    hantek_protocol_t *proto,
    uint8_t *data,
    size_t len)
{
    if (!proto || !data || !len)
        return HANTEK_ERR_INVALID_PARAMETER;

    return proto->transport.ops->bulk_in(
        proto->transport.ctx,
        data,
        len
    );
}


/* ---------------------------------------------------------
 * Send a command and receive one response packet
 * --------------------------------------------------------- */

int hantek_protocol_query(
    hantek_protocol_t *proto,
    const uint8_t *command,
    size_t command_len,
    uint8_t *response,
    size_t response_capacity)
{
    if (!proto || !command || !command_len || !response)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (response_capacity < HANTEK_PACKET_HS)
        return HANTEK_ERR_BUFFER_TOO_SMALL;

    int ret = hantek_protocol_send(
        proto,
        command,
        command_len
    );

    if (ret < 0)
        return ret;

    return hantek_protocol_recv(
        proto,
        response,
        proto->packet_size
    );
}


/* ---------------------------------------------------------
 * Reset acquisition engine and read FPGA version
 * --------------------------------------------------------- */

int hantek_protocol_reset(
    hantek_protocol_t *proto,
    uint16_t *fpga_version)
{
    if (!proto || !fpga_version)
        return HANTEK_ERR_INVALID_PARAMETER;

    uint8_t response[HANTEK_PACKET_HS];

    int ret = hantek_protocol_query(
        proto,
        cmd_reset,
        sizeof(cmd_reset),
        response,
        sizeof(response)
    );

    if (ret < 0)
        return ret;

    if (ret < 2)
        return HANTEK_ERR_PROTOCOL;

    *fpga_version = read_le16(response);

    return HANTEK_OK;
}

/* ---------------------------------------------------------
 * acquisition state reading
 * --------------------------------------------------------- */

int hantek_protocol_get_state(
    hantek_protocol_t *proto,
    uint16_t *state)
{
    static const uint8_t cmd_state[] = {
        0x06, 0x00
    };

    if (!proto || !state)
        return HANTEK_ERR_INVALID_PARAMETER;

    uint8_t response[HANTEK_PACKET_HS];

    int ret = hantek_protocol_query(
        proto,
        cmd_state,
        sizeof(cmd_state),
        response,
        sizeof(response)
    );

    if (ret < 0)
        return ret;

    if (ret < 2)
        return HANTEK_ERR_PROTOCOL;

    *state = read_le16(response);

    return HANTEK_OK;
}

/* ---------------------------------------------------------
 * Extract a string from a device information field
 * --------------------------------------------------------- */

static void parse_info_field(
    const uint8_t *raw,
    size_t raw_len,
    size_t offset,
    size_t field_len,
    char *dst,
    size_t dst_capacity)
{
    size_t i = 0;

    if (dst_capacity == 0)
        return;

    if (offset < raw_len) {

        size_t available = raw_len - offset;

        if (field_len > available)
            field_len = available;

        while (i < field_len &&
               i < dst_capacity - 1) {

            uint8_t c = raw[offset + i];

            if (c == 0xFF || c == 0x00)
                break;

            dst[i++] = (char)c;
        }
    }

    dst[i] = '\0';
}


/* ---------------------------------------------------------
 * Extract numerical PCB revision
 * --------------------------------------------------------- */

static uint32_t parse_pcb_revision(
    const uint8_t *field,
    size_t len)
{
    uint32_t revision = 0;

    for (size_t i = 0; i < len; i++) {

        uint8_t c = field[i];

        if (c >= '0' && c <= '9')
            revision = revision * 10 + (c - '0');
    }

    return revision;
}


/* ---------------------------------------------------------
 * Read device identification
 * --------------------------------------------------------- */

int hantek_protocol_read_info(
    hantek_protocol_t *proto,
    hantek_device_info_t *info)
{
    if (!proto || !info)
        return HANTEK_ERR_INVALID_PARAMETER;

    memset(info, 0, sizeof(*info));

    int ret = proto->transport.ops->control_in(
        proto->transport.ctx,
        HANTEK_REQ_AREA,
        HANTEK_AREA_INFO,
        info->raw,
        sizeof(info->raw)
    );

    if (ret < 0)
        return ret;

    info->raw_len = (size_t)ret;

    parse_info_field(
        info->raw, info->raw_len,
        6, 8,
        info->name, sizeof(info->name)
    );

    parse_info_field(
        info->raw, info->raw_len,
        14, 6,
        info->pcb_version, sizeof(info->pcb_version)
    );

    parse_info_field(
        info->raw, info->raw_len,
        34, 8,
        info->serial, sizeof(info->serial)
    );

    if (info->raw_len >= 20) {
        info->pcb_revision = parse_pcb_revision(
            &info->raw[14], 6
        );
    }

    return HANTEK_OK;
}

/* ---------------------------------------------------------
 * Read and decode BCD firmware version
 * --------------------------------------------------------- */

int hantek_protocol_read_driver_version(
    hantek_protocol_t *proto,
    char version[HANTEK_DRIVER_VERSION_LEN])
{
    if (!proto || !version)
        return HANTEK_ERR_INVALID_PARAMETER;

    uint8_t raw[4];

    version[0] = '\0';

    int ret = proto->transport.ops->control_in(
        proto->transport.ctx,
        HANTEK_REQ_DRIVER_VERSION,
        HANTEK_AREA_DRIVER_VERSION,
        raw,
        sizeof(raw)
    );

    if (ret < 0)
        return ret;

    if (ret != sizeof(raw))
        return HANTEK_ERR_PROTOCOL;

    /* Validate all BCD digits before decoding. */

    for (size_t i = 0; i < sizeof(raw); i++) {

        uint8_t hi = raw[i] >> 4;
        uint8_t lo = raw[i] & 0x0F;

        if (hi > 9 || lo > 9)
            return HANTEK_ERR_PROTOCOL;
    }

    /* Convert BCD digits to ASCII characters. */

    for (size_t i = 0; i < sizeof(raw); i++) {

        version[2 * i] =
            '0' + (raw[i] >> 4);

        version[2 * i + 1] =
            '0' + (raw[i] & 0x0F);
    }

    version[8] = '\0';

    return HANTEK_OK;
}

/* ---------------------------------------------------------
 * Write a peripheral SPI register
 * --------------------------------------------------------- */

int hantek_protocol_spi_write(
    hantek_protocol_t *proto,
    hantek_spi_chip_t chip,
    uint8_t reg,
    uint16_t value)
{
    if (!proto)
        return HANTEK_ERR_INVALID_PARAMETER;

    switch (chip) {
        case HANTEK_SPI_SHIFT_REGISTERS:
        case HANTEK_SPI_PLL:
        case HANTEK_SPI_ADC:
            break;

        default:
            return HANTEK_ERR_INVALID_PARAMETER;
    }

    const uint8_t command[8] = {
        0x08,
        0x00,
        0x00,
        (uint8_t)(value & 0xFF),
        (uint8_t)(value >> 8),
        reg,
        (uint8_t)chip,
        0x00
    };

    return hantek_protocol_send(
        proto,
        command,
        sizeof(command)
    );
}
