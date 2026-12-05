
#ifndef HANTEK_TRANSPORT_MOCK_H
#define HANTEK_TRANSPORT_MOCK_H

#include "transport.h"

#define MOCK_MAX_CALLS 128
#define MOCK_MAX_DATA  64

typedef enum {
    MOCK_CONTROL_IN,
    MOCK_CONTROL_OUT,
    MOCK_BULK_IN,
    MOCK_BULK_OUT,
    MOCK_DELAY
} mock_call_type_t;


typedef struct {
    mock_call_type_t type;

    uint8_t request;
    uint16_t value;

    size_t len;
    uint8_t data[MOCK_MAX_DATA];

    uint64_t delay_ms;
} mock_call_t;


typedef struct {
    mock_call_t calls[MOCK_MAX_CALLS];

    size_t call_count;

    size_t fail_at;
    int fail_error;

    uint64_t total_delay_ms;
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

#endif

