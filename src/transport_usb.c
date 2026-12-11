
#define _POSIX_C_SOURCE 200809L

#include <stdbool.h>
#include <string.h>
#include <limits.h>
#include <time.h>
#include <errno.h>

#include "transport_usb.h"
#include "hantek_error.h"


/* USB control transfer request types */

#define USB_CONTROL_IN  0xC0
#define USB_CONTROL_OUT 0x40


/* ---------------------------------------------------------
 * Control transfers
 * --------------------------------------------------------- */

static int usb_control_in(
    void *ctx,
    uint8_t request,
    uint16_t value,
    uint8_t *data,
    size_t len)
{
    transport_usb_t *usb = ctx;

    if (len > UINT16_MAX || (!data && len))
        return HANTEK_ERR_INVALID_PARAMETER;

    return libusb_control_transfer(
        usb->handle,
        USB_CONTROL_IN,
        request,
        value,
        0,
        data,
        (uint16_t)len,
        HANTEK_USB_TIMEOUT_MS
    );
}


static int usb_control_out(
    void *ctx,
    uint8_t request,
    uint16_t value,
    const uint8_t *data,
    size_t len)
{
    transport_usb_t *usb = ctx;

    if (len > UINT16_MAX || (!data && len))
        return HANTEK_ERR_INVALID_PARAMETER;

    int ret = libusb_control_transfer(
        usb->handle,
        USB_CONTROL_OUT,
        request,
        value,
        0,
        (uint8_t *)data,
        (uint16_t)len,
        HANTEK_USB_TIMEOUT_MS
    );

    if (ret < 0)
        return ret;

    if ((size_t)ret != len)
        return HANTEK_ERR_SHORT_WRITE;

    return HANTEK_OK;
}

/* ---------------------------------------------------------
 * Real clock
 * --------------------------------------------------------- */

static uint64_t usb_monotonic_ms(void *ctx)
{
    (void)ctx;

    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);

    return (uint64_t)ts.tv_sec * 1000u +
           (uint64_t)ts.tv_nsec / 1000000u;
}

/* ---------------------------------------------------------
 * Bulk transfers
 * --------------------------------------------------------- */

static int usb_bulk_out(
    void *ctx,
    const uint8_t *data,
    size_t len)
{
    transport_usb_t *usb = ctx;
    int transferred = 0;

    if (len > INT_MAX || (!data && len))
        return HANTEK_ERR_INVALID_PARAMETER;

    int ret = libusb_bulk_transfer(
        usb->handle,
        HANTEK_USB_EP_OUT,
        (uint8_t *)data,
        (int)len,
        &transferred,
        HANTEK_USB_TIMEOUT_MS
    );

    if (ret < 0)
        return ret;

    if ((size_t)transferred != len)
        return HANTEK_ERR_SHORT_WRITE;

    return HANTEK_OK;
}


static int usb_bulk_in(
    void *ctx,
    uint8_t *data,
    size_t len)
{
    transport_usb_t *usb = ctx;
    int transferred = 0;

    const size_t packet = HANTEK_USB_PACKET_SIZE;

    if (!data || len == 0 || len > INT_MAX)
        return HANTEK_ERR_INVALID_PARAMETER;

    /* Round transfer length up to a packet boundary. */

    size_t transfer_len =
        ((len + packet - 1) / packet) * packet;

    if (transfer_len > INT_MAX)
        return HANTEK_ERR_INVALID_PARAMETER;

    bool direct = (transfer_len == len);

    uint8_t *dst = data;

    if (!direct) {
        if (transfer_len > usb->rx_capacity)
            return HANTEK_ERR_BUFFER_TOO_SMALL;

        dst = usb->rx_buffer;
    }

    int ret = libusb_bulk_transfer(
        usb->handle,
        HANTEK_USB_EP_IN,
        dst,
        (int)transfer_len,
        &transferred,
        HANTEK_USB_TIMEOUT_MS
    );

    if (ret < 0)
        return ret;

    /* Return no more bytes than requested. */

    size_t received = (size_t)transferred;

    if (received > len)
        received = len;

    if (!direct)
        memcpy(data, dst, received);

    return (int)received;
}


/* ---------------------------------------------------------
 * Delay
 * --------------------------------------------------------- */

static void usb_delay(void *ctx, uint64_t ms)
{
    (void)ctx;

    struct timespec ts = {
        .tv_sec  = (time_t)(ms / 1000),
        .tv_nsec = (long)((ms % 1000) * 1000000)
    };

    while (nanosleep(&ts, &ts) < 0 && errno == EINTR)
        ;
}


/* ---------------------------------------------------------
 * Transport operations table
 * --------------------------------------------------------- */

static const transport_ops_t usb_ops = {
    .control_in  = usb_control_in,
    .control_out = usb_control_out,
    .bulk_in     = usb_bulk_in,
    .bulk_out    = usb_bulk_out,
    .delay       = usb_delay,
    .monotonic_ms = usb_monotonic_ms
};


/* ---------------------------------------------------------
 * Public USB transport functions
 * --------------------------------------------------------- */

int transport_usb_open(
    transport_usb_t *usb,
    uint8_t *rx_buffer,
    size_t rx_capacity)
{
    if (!usb || !rx_buffer ||
        rx_capacity < HANTEK_USB_PACKET_SIZE)
        return HANTEK_ERR_INVALID_PARAMETER;

    memset(usb, 0, sizeof(*usb));

    usb->rx_buffer   = rx_buffer;
    usb->rx_capacity = rx_capacity;

    int ret = libusb_init(&usb->usb_ctx);

    if (ret < 0)
        return ret;

    libusb_device **devices = NULL;

    ssize_t count = libusb_get_device_list(
        usb->usb_ctx, &devices
    );

    if (count < 0) {
        ret = (int)count;
        goto fail;
    }

    ret = HANTEK_ERR_NOT_FOUND;

    for (ssize_t i = 0; i < count; i++) {

        struct libusb_device_descriptor desc;

        if (libusb_get_device_descriptor(
                devices[i], &desc) < 0)
            continue;

        if (desc.idVendor != HANTEK_USB_VID ||
            desc.idProduct != HANTEK_USB_PID)
            continue;

        ret = libusb_open(
            devices[i], &usb->handle
        );

        break;
    }

    libusb_free_device_list(devices, 1);

    if (ret < 0)
        goto fail;

    ret = libusb_claim_interface(
        usb->handle,
        HANTEK_USB_INTERFACE
    );

    if (ret < 0)
        goto fail;

    return HANTEK_OK;

fail:

    if (usb->handle)
        libusb_close(usb->handle);

    if (usb->usb_ctx)
        libusb_exit(usb->usb_ctx);

    memset(usb, 0, sizeof(*usb));

    return ret;
}


void transport_usb_close(transport_usb_t *usb)
{
    if (!usb)
        return;

    if (usb->handle) {
        libusb_release_interface(
            usb->handle,
            HANTEK_USB_INTERFACE
        );

        libusb_close(usb->handle);
    }

    if (usb->usb_ctx)
        libusb_exit(usb->usb_ctx);

    memset(usb, 0, sizeof(*usb));
}


transport_t transport_usb_get_transport(
    transport_usb_t *usb)
{
    return (transport_t) {
        .ops = &usb_ops,
        .ctx = usb
    };
}

