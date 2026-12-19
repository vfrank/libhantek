#ifndef HANTEK_INTERNAL_H
#define HANTEK_INTERNAL_H

#include "hantek.h"
#include "transport.h"

typedef enum {
    HANTEK_DEVICE_CLOSED = 0,
    HANTEK_DEVICE_OPEN,
    HANTEK_DEVICE_CONFIGURED,
    HANTEK_DEVICE_ERROR
} hantek_device_state_t;

/*
 * Open a device using a borrowed transport.
 *
 * The caller owns the transport context and must
 * keep it alive until hantek_close() returns.
 */

int hantek_open_with_transport(
    hantek_device_t *device,
    transport_t transport);

/*
 * Internal state inspection for diagnostics
 * and unit testing.
 */

int hantek_get_state(
    const hantek_device_t *device,
    hantek_device_state_t *state);

#endif
