#include <stdio.h>
#include <stdint.h>

#include "transport_usb.h"
#include "hantek_error.h"

int main(void)
{
    transport_usb_t usb;
    uint8_t scratch[512];

    int ret = transport_usb_open(
        &usb,
        scratch,
        sizeof(scratch)
    );

    if (ret < 0) {
        fprintf(stderr, "Open failed: %d\n", ret);
        return 1;
    }

    printf("Device opened successfully\n");

    transport_t transport =
        transport_usb_get_transport(&usb);

    uint8_t ready[10];

    ret = transport.ops->control_in(
        transport.ctx,
        0xB2,
        0,
        ready,
        sizeof(ready)
    );

    if (ret < 0) {
        fprintf(stderr, "Control read failed: %d\n", ret);
        transport_usb_close(&usb);
        return 1;
    }

    printf("Ready response (%d bytes):", ret);

    for (int i = 0; i < ret; i++)
        printf(" %02X", (unsigned)ready[i]);

    printf("\n");

    if (ret > 0)
        printf("High-speed flag: %u\n",
               (unsigned)ready[0]);

    transport_usb_close(&usb);

    printf("Device closed\n");

    return 0;
}

