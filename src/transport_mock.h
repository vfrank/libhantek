
#ifndef HANTEK_TRANSPORT_MOCK_H
#define HANTEK_TRANSPORT_MOCK_H

#include <stdbool.h>
#include "transport.h"

#define MOCK_MAX_CALLS 4096
#define MOCK_MAX_DATA  64
#define MOCK_MAX_RESPONSES  32
#define MOCK_MAX_CONTROL_RESPONSES 8


typedef enum {
    MOCK_CONTROL_IN,
    MOCK_CONTROL_OUT,
    MOCK_BULK_IN,
    MOCK_BULK_OUT,
    MOCK_DELAY
} mock_call_type_t;

typedef struct {
    uint8_t request;
    uint16_t value;

    const uint8_t *data;
    size_t len;
} mock_control_response_t;


typedef struct {
    mock_call_type_t type;

    uint8_t request;
    uint16_t value;

    size_t len;
    uint8_t data[MOCK_MAX_DATA];

    uint64_t delay_ms;
} mock_call_t;


typedef struct {
   const uint8_t *data;
   size_t len;
} mock_response_t;

typedef int (*mock_bulk_generator_t)(
    void *ctx,
    const mock_call_t *command,
    uint8_t *data,
    size_t len);

typedef struct {
    mock_call_t calls[MOCK_MAX_CALLS];

    size_t call_count;

    /* Optional caller-owned trace storage. */
    mock_call_t *trace_buffer;
    size_t trace_capacity;

    size_t fail_at;
    int fail_error;

    size_t second_fail_at;
    int second_fail_error;

    uint64_t total_delay_ms;

    /* Optional bulk response generator. */

    mock_bulk_generator_t bulk_generator;
    void *bulk_generator_ctx;

    /* Last successfully transmitted command. */

    mock_call_t last_bulk_out;
    bool last_bulk_out_valid;

    /* Scripted control input responses. */

    mock_response_t responses[MOCK_MAX_RESPONSES];

    size_t response_count;
    size_t response_next;

    mock_control_response_t
        control_responses[MOCK_MAX_CONTROL_RESPONSES];

    size_t control_response_count;
    bool strict_control_responses;

    bool strict_responses;
} transport_mock_t;


void transport_mock_init(
    transport_mock_t *mock
);

transport_t transport_mock_get_transport(
    transport_mock_t *mock
);

void transport_mock_set_failure(
    transport_mock_t *mock,
    size_t call_index,
    int error
);

int transport_mock_queue_response(
    transport_mock_t *mock,
    const uint8_t *data,
    size_t len
);

void transport_mock_set_strict(
    transport_mock_t *mock,
    bool enabled
);

void transport_mock_set_second_failure(
    transport_mock_t *mock,
    size_t call_index,
    int error);

int transport_mock_add_control_response(
    transport_mock_t *mock,
    uint8_t request,
    uint16_t value,
    const uint8_t *data,
    size_t len);

void transport_mock_set_control_strict(
    transport_mock_t *mock,
    bool enabled);

/*
 * Select caller-owned trace storage after resetting the trace.
 * NULL with capacity 0 restores the built-in buffer.
 */
int transport_mock_set_trace_buffer(
    transport_mock_t *mock,
    mock_call_t *buffer,
    size_t capacity);

const mock_call_t *transport_mock_trace(
    const transport_mock_t *mock);

void transport_mock_reset_trace(
    transport_mock_t *mock);

void transport_mock_set_bulk_generator(
    transport_mock_t *mock,
    mock_bulk_generator_t generator,
    void *ctx);

#endif

