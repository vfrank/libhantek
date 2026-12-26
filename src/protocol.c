
#include "hantek.h"
#include "protocol.h"
#include <string.h>
#include <math.h>
#include <stdio.h>
#include "hantek_error.h"


static const uint8_t preamble[] = {
    0x0F, 0x03, 0x03, 0x03,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00
};

static const uint8_t cmd_reset[] = {
    0x0C, 0x00
};

static const uint32_t timebase_divisors[HANTEK_TIMEBASE_COUNT] = {
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    2, 5, 10, 25, 50, 100,
    250, 500, 1000, 2500,
    5000, 10000, 25000, 50000,
    100000, 250000, 500000, 1000000,
    2500000, 5000000, 10000000,
    25000000, 50000000, 100000000,
    250000000, 500000000
};


static inline uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)p[0] |
           ((uint16_t)p[1] << 8);
}


static inline void write_le32(
    uint8_t *dst,
    uint32_t value)
{
    dst[0] = (uint8_t)value;
    dst[1] = (uint8_t)(value >> 8);
    dst[2] = (uint8_t)(value >> 16);
    dst[3] = (uint8_t)(value >> 24);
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
        !transport.ops->delay       ||
        !transport.ops->monotonic_ms)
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

int hantek_protocol_set_timebase(
    hantek_protocol_t *proto,
    uint8_t timebase)
{
    if (!proto ||
    timebase >= HANTEK_TIMEBASE_COUNT)
    return HANTEK_ERR_INVALID_PARAMETER;

    uint8_t command[6] = {
        0x0F, 0x00
    };

    write_le32(
        &command[2],
        timebase_divisors[timebase] - 1
    );

    return hantek_protocol_send(
        proto,
        command,
        sizeof(command)
    );
}


int hantek_protocol_set_trigger_source(
    hantek_protocol_t *proto,
    const hantek_config_t *cfg,
    bool peak)
{
    if (!proto)
        return HANTEK_ERR_INVALID_PARAMETER;

    int ret = hantek_config_validate(cfg);

    if (ret < 0)
        return ret;

    uint8_t t = cfg->timebase;
    uint8_t m = hantek_config_channel_mask(cfg);
    unsigned n = hantek_config_enabled_count(cfg);
    uint8_t k = hantek_config_channel_mode(cfg);

    uint8_t source = cfg->trigger.source;

    uint8_t x;
    uint8_t y;
    uint8_t z;

    switch (n) {
        case 1:
            if (t < 7)
                x = 0;
            else if (t == 7)
                x = 1;
            else
                x = (t != 8) + 2;

            y = 3 - x;
            break;

        case 2:
            x = t < 8 ? 0 : (t != 8) + 1;
            y = 2 - x;
            break;

        default:
            x = t > 8;
            y = 1 - x;
            break;
    }

    uint8_t uv6 = m >> source;

    switch (k) {
        case 1:
            z = 0;
            break;

        case 2:
            if (n == 1)
                z = !(m == 1 || m == 4);
            else
                z = uv6 == 1;
            break;

        default:
            z = source;
            break;
    }

    const uint8_t command[6] = {
        0x12,
        0x00,
        (uint8_t)((peak << 6) | (m << 2) | x),
        0x00,
        (uint8_t)(y & 3),
        (uint8_t)(((~uv6 & 1) << 2) | z)
    };

    return hantek_protocol_send(
        proto,
        command,
        sizeof(command)
    );
}

int hantek_protocol_set_trigger_level(
    hantek_protocol_t *proto,
    uint8_t level)
{
    if (!proto || level > HANTEK_TRIGGER_LEVEL_MAX)
        return HANTEK_ERR_INVALID_PARAMETER;

    unsigned mid = level;

    uint8_t hi = mid + 4 > HANTEK_TRIGGER_LEVEL_MAX
               ? HANTEK_TRIGGER_LEVEL_MAX
               : mid + 4;

    uint8_t lo = mid < 4
               ? 0
               : mid - 4;

    uint8_t command[26] = {0};

    command[0] = 0x07;

    for (unsigned g = 0; g < 4; g++) {

        unsigned offset = 2 + g * 4;

        command[offset + 0] = hi;
        command[offset + 1] = hi;
        command[offset + 2] = lo;
        command[offset + 3] = lo;
    }

    memset(&command[18], level, 8);

    return hantek_protocol_send(
        proto,
        command,
        sizeof(command)
    );
}

int hantek_protocol_set_trigger_edge(
    hantek_protocol_t *proto,
    hantek_trigger_slope_t slope)
{
    if (!proto)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (slope != HANTEK_TRIGGER_RISING &&
        slope != HANTEK_TRIGGER_FALLING)
        return HANTEK_ERR_INVALID_PARAMETER;

    const uint8_t command[6] = {
        0x11,
        0x00,
        0x00,
        slope == HANTEK_TRIGGER_FALLING,
        0x00,
        0x00
    };

    return hantek_protocol_send(
        proto,
        command,
        sizeof(command)
    );
}

static inline void write_le48(
    uint8_t *dst,
    uint64_t value)
{
    for (unsigned i = 0; i < 6; i++)
        dst[i] = (uint8_t)(value >> (8 * i));
}


uint32_t hantek_protocol_pre_trigger_samples(
    uint32_t buffer_len,
    double percent)
{
    return (uint32_t)floor(
        percent * buffer_len * 0.01
    );
}


int hantek_protocol_set_horizontal(
    hantek_protocol_t *proto,
    double interval_ns,
    uint32_t buffer_len,
    double percent,
    uint16_t fpga_version)
{
    if (!proto ||
        !isfinite(interval_ns) ||
        interval_ns <= 0.0 ||
        buffer_len == 0 ||
        !(percent >= 0.0 && percent <= 100.0))
        return HANTEK_ERR_INVALID_PARAMETER;

    double latency;

    switch (fpga_version) {
        case 0xA000:
        case 0xA00A:
        case 0xA00B:
            latency = 246.0;
            break;

        default:
            latency = 230.0;
            break;
    }

    double b = buffer_len;

    double pre =
        hantek_protocol_pre_trigger_samples(
            buffer_len, percent
        );

    double first =
        (latency + (pre + 100.0) * interval_ns)
        * 0.125;

    double second =
        (b - pre + 8.0) * interval_ns
        * 0.125;

    if (interval_ns < 200.0) {
        first = ceil(first);
        second = ceil(second);
    } else {
        first = floor(first);
        second = floor(second);
    }

    const double max_counter = 281474976710655.0;

    if (first > max_counter ||
        second > max_counter)
        return HANTEK_ERR_INVALID_PARAMETER;

    uint8_t command[14] = {0};

    command[0] = 0x10;

    write_le48(&command[2], (uint64_t)first);
    write_le48(&command[8], (uint64_t)second);

    return hantek_protocol_send(
        proto,
        command,
        sizeof(command)
    );
}


int hantek_protocol_set_channel_position(
    hantek_protocol_t *proto,
    unsigned ch,
    uint16_t word)
{
    if (!proto || ch >= HANTEK_MAX_CHANNELS)
        return HANTEK_ERR_INVALID_PARAMETER;

    static const uint8_t channel_id[4] = {
        0x00,
        0x01,
        0x02,
        0x04
    };

    const uint8_t command[4] = {
        channel_id[ch],
        0x00,
        (uint8_t)word,
        (uint8_t)(word >> 8)
    };

    return hantek_protocol_send(
        proto,
        command,
        sizeof(command)
    );
}

int hantek_protocol_start(
    hantek_protocol_t *proto,
    hantek_trigger_sweep_t sweep)
{
    if (!proto)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (sweep != HANTEK_TRIGGER_AUTO &&
        sweep != HANTEK_TRIGGER_NORMAL)
        return HANTEK_ERR_INVALID_PARAMETER;

    uint8_t command[4] = {
        0x03,
        0x00,
        sweep == HANTEK_TRIGGER_AUTO ? 1 : 0,
        0x00
    };

    return hantek_protocol_send(
        proto, command, sizeof(command)
    );
}


int hantek_protocol_stop(
    hantek_protocol_t *proto)
{
    static const uint8_t command[] = {
        0x03, 0x00, 0x04, 0x00
    };

    return hantek_protocol_send(
        proto, command, sizeof(command)
    );
}


int hantek_protocol_get_buffer_status(
    hantek_protocol_t *proto,
    hantek_buffer_status_t *status)
{
    if (!proto || !status)
        return HANTEK_ERR_INVALID_PARAMETER;

    static const uint8_t command[] = {
        0x0D, 0x00
    };

    uint8_t response[HANTEK_PACKET_HS];

    int ret = hantek_protocol_query(
        proto,
        command,
        sizeof(command),
        response,
        sizeof(response)
    );

    if (ret < 0)
        return ret;

    if (ret < 4)
        return HANTEK_ERR_PROTOCOL;

    status->trigger_address =
        read_le16(&response[0]);

    status->end_address =
        read_le16(&response[2]);

    return HANTEK_OK;
}


int hantek_protocol_set_read_address(
    hantek_protocol_t *proto,
    uint16_t address)
{
    uint8_t command[4] = {
        0x0E,
        0x00,
        (uint8_t)address,
        (uint8_t)(address >> 8)
    };

    return hantek_protocol_send(
        proto, command, sizeof(command)
    );
}


int hantek_protocol_readback(
    hantek_protocol_t *proto,
    uint32_t bytes)
{
    if (!proto ||
        bytes == 0 ||
        bytes > 65536 ||
        (bytes & 1))
        return HANTEK_ERR_INVALID_PARAMETER;

    uint16_t words = (uint16_t)(bytes / 2);

    uint8_t command[4] = {
        0x05,
        0x00,
        (uint8_t)words,
        (uint8_t)(words >> 8)
    };

    return hantek_protocol_send(
        proto, command, sizeof(command)
    );
}


