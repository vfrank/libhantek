
#ifndef HANTEK_TRANSPORT_H
#define HANTEK_TRANSPORT_H

#include <stddef.h>
#include <stdint.h>

/*
 * Read operations:
 *   >= 0 : number of bytes received
 *   <  0 : error
 *
 * Write operations:
 *      0 : success
 *   <  0 : error
 */

typedef struct {
    int (*control_in)(
        void *ctx,
        uint8_t request,
        uint16_t value,
        uint8_t *data,
        size_t len
    );

    int (*control_out)(
        void *ctx,
        uint8_t request,
        uint16_t value,
        const uint8_t *data,
        size_t len
    );

    int (*bulk_in)(
        void *ctx,
        uint8_t *data,
        size_t len
    );

    int (*bulk_out)(
        void *ctx,
        const uint8_t *data,
        size_t len
    );

    void (*delay)(
        void *ctx,
        uint64_t ms
    );

    uint64_t (*monotonic_ms)(void *ctx);

} transport_ops_t;

typedef struct {
    const transport_ops_t *ops;
    void *ctx;
} transport_t;

#endif

