#include <stdlib.h>

#include "hantek.h"

#include "transport_usb.h"
#include "protocol.h"
#include "calibration.h"
#include "hardware.h"
#include "config.h"
#include "acquisition.h"


typedef enum {
    HANTEK_DEVICE_CLOSED = 0,
    HANTEK_DEVICE_OPEN,
    HANTEK_DEVICE_CONFIGURED
} hantek_device_state_t;


struct hantek_device {

    hantek_device_state_t state;

    /* Communication */

    transport_usb_t usb;
    hantek_protocol_t protocol;

    /* Device information */

    hantek_device_info_t info;
    uint16_t fpga_version;

    /* Calibration */

    hantek_calibration_t calibration;
    hantek_amp_calibration_t amp_calibration;

    /* Current configuration */

    hantek_config_t config;

    /* Transport scratch buffer */

    uint8_t usb_buffer[HANTEK_USB_PACKET_SIZE];
};


int hantek_create(hantek_device_t **device)
{
    if (device == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    *device = NULL;

    hantek_device_t *ctx = calloc(1, sizeof(*ctx));

    if (ctx == NULL)
        return HANTEK_ERR_NO_MEMORY;

    ctx->state = HANTEK_DEVICE_CLOSED;

    *device = ctx;

    return HANTEK_OK;
}


void hantek_destroy(hantek_device_t *device)
{
    if (device == NULL)
        return;

    hantek_close(device);

    free(device);
}

int hantek_open(hantek_device_t *device)
{
    if (device == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_CLOSED)
        return HANTEK_ERR_INVALID_STATE;

    int rc;

    /* Open USB transport. */

    rc = transport_usb_open(
        &device->usb,
        device->usb_buffer,
        sizeof(device->usb_buffer));

    if (rc != HANTEK_OK)
        return rc;

    /* Initialize protocol. */

    rc = hantek_protocol_init(
        &device->protocol,
        transport_usb_get_transport(&device->usb));

    if (rc != HANTEK_OK)
        goto fail;

    /* Reset device and obtain FPGA version. */

    rc = hantek_protocol_reset(
        &device->protocol,
        &device->fpga_version);

    if (rc != HANTEK_OK)
        goto fail;

    /* Read device information. */

    rc = hantek_protocol_read_info(
        &device->protocol,
        &device->info);

    if (rc != HANTEK_OK)
        goto fail;

    /* Read factory calibration. */

    rc = hantek_calibration_read(
        &device->protocol,
        &device->calibration);

    if (rc != HANTEK_OK)
        goto fail;

    /* Read amplitude calibration. */

    rc = hantek_amp_calibration_read(
        &device->protocol,
        &device->amp_calibration);

    if (rc == HANTEK_ERR_BAD_CALIBRATION) {

        hantek_amp_calibration_default(
            &device->amp_calibration);

    } else if (rc != HANTEK_OK) {

        goto fail;
    }

    /* Initialize ADC and PLL. */

    rc = hantek_hardware_init(
        &device->protocol);

    if (rc != HANTEK_OK)
        goto fail;

    /* Initialization completed successfully. */

    device->state = HANTEK_DEVICE_OPEN;

    return HANTEK_OK;

fail:

    transport_usb_close(&device->usb);

    device->state = HANTEK_DEVICE_CLOSED;

    return rc;
}

void hantek_close(hantek_device_t *device)
{
    if (device == NULL)
        return;

    if (device->state == HANTEK_DEVICE_CLOSED)
        return;

    /* Best-effort acquisition stop. */

    if (device->state == HANTEK_DEVICE_CONFIGURED) {

        (void)hantek_protocol_stop(
            &device->protocol);
    }

    /* Release USB resources. */

    transport_usb_close(&device->usb);

    device->state = HANTEK_DEVICE_CLOSED;
}

int hantek_get_info(
    const hantek_device_t *device,
    hantek_device_info_t *info)
{
    if (device == NULL || info == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state == HANTEK_DEVICE_CLOSED)
        return HANTEK_ERR_INVALID_STATE;

    *info = device->info;

    return HANTEK_OK;
}

int hantek_configure(
    hantek_device_t *device,
    const hantek_config_t *config)
{
    if (device == NULL || config == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state == HANTEK_DEVICE_CLOSED)
        return HANTEK_ERR_INVALID_STATE;

    /* Validate before modifying hardware. */

    int rc = hantek_config_validate(config);

    if (rc != HANTEK_OK)
        return rc;

    /*
     * Invalidate the previous configuration
     * before modifying hardware registers.
     */

    device->state = HANTEK_DEVICE_OPEN;

    rc = hantek_hardware_configure(
        &device->protocol,
        config,
        &device->calibration,
        &device->amp_calibration,
        device->info.pcb_revision,
        device->fpga_version);

    if (rc != HANTEK_OK)
        return rc;

    /* Commit the configuration. */

    device->config = *config;

    device->state = HANTEK_DEVICE_CONFIGURED;

    return HANTEK_OK;
}

int hantek_get_config(
    const hantek_device_t *device,
    hantek_config_t *config)
{
    if (device == NULL || config == NULL)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_CONFIGURED)
        return HANTEK_ERR_INVALID_STATE;

    *config = device->config;

    return HANTEK_OK;
}

int hantek_capture(
    hantek_device_t *device,
    uint8_t *buffer,
    size_t capacity,
    uint32_t timeout_ms,
    hantek_frame_t *frame)
{
    /*
     * Invalidate the output descriptor even if
     * validation fails.
     */

    if (frame != NULL)
        *frame = (hantek_frame_t){0};

    if (device == NULL ||
        buffer == NULL ||
        frame == NULL ||
        timeout_ms == 0)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (device->state != HANTEK_DEVICE_CONFIGURED)
        return HANTEK_ERR_INVALID_STATE;

    return hantek_acquisition_capture(
        &device->protocol,
        &device->config,
        buffer,
        capacity,
        timeout_ms,
        frame);
}



