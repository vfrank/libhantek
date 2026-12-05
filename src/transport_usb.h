
#ifndef HANTEK_TRANSPORT_USB_H
#define HANTEK_TRANSPORT_USB_H

#include <libusb-1.0/libusb.h>

#include "transport.h"

#define HANTEK_USB_VID          0x04B5
#define HANTEK_USB_PID          0x6CDE

#define HANTEK_USB_INTERFACE    0

#define HANTEK_USB_EP_OUT       0x02
#define HANTEK_USB_EP_IN        0x86

#define HANTEK_USB_PACKET_SIZE  512
#define HANTEK_USB_TIMEOUT_MS   2000

typedef struct {
    libusb_context       *usb_ctx;
    libusb_device_handle *handle;

    uint8_t *rx_buffer;
    size_t   rx_capacity;

} transport_usb_t;

int transport_usb_open(
    transport_usb_t *usb,
    uint8_t *rx_buffer,
    size_t rx_capacity
);

void transport_usb_close(
    transport_usb_t *usb
);

transport_t transport_usb_get_transport(
    transport_usb_t *usb
);

#endif

