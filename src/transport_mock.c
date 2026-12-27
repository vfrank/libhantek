
#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include <limits.h>

#include "transport_mock.h"
#include "hantek_error.h"



static int record_call(
    transport_mock_t *mock,
    const mock_call_t *call)
{
    size_t capacity = mock->trace_buffer
        ? mock->trace_capacity : MOCK_MAX_CALLS;

    if (mock->call_count >= capacity)
        return HANTEK_ERR_BUFFER_TOO_SMALL;

    size_t index = mock->call_count++;

    mock_call_t *trace = mock->trace_buffer
        ? mock->trace_buffer : mock->calls;

    trace[index] = *call;

    if (call->type != MOCK_DELAY) {

        if (index == mock->fail_at)
            return mock->fail_error;

        if (index == mock->second_fail_at)
            return mock->second_fail_error;
    }

    return HANTEK_OK;
}

static int mock_control_in(
    void *ctx,
    uint8_t request,
    uint16_t value,
    uint8_t *data,
    size_t len)
{
    transport_mock_t *mock = ctx;

    if ((!data && len) || len > INT_MAX)
        return HANTEK_ERR_INVALID_PARAMETER;

    mock_call_t call = {
        .type = MOCK_CONTROL_IN,
        .request = request,
        .value = value,
        .len = len
    };

    int ret = record_call(mock, &call);

    if (ret < 0)
        return ret;

    /*
     * Search for an explicitly registered response.
     */

    for (size_t i = 0;
         i < mock->control_response_count;
         i++) {

        const mock_control_response_t *response =
            &mock->control_responses[i];

        if (response->request != request ||
            response->value != value)
            continue;

        if (response->len > len)
            return HANTEK_ERR_BUFFER_TOO_SMALL;

        if (response->len)
            memcpy(data,
                   response->data,
                   response->len);

        return (int)response->len;
    }

    /*
     * Default readiness response.
     */

    if (request == 0xB2 && value == 0) {

        if (len == 0)
            return 0;

        memset(data, 0, len);

        data[0] = 0x01;

        return 1;
    }

    /* Generate a response if configured. */

    if (mock->bulk_generator) {

        if (!mock->last_bulk_out_valid)
            return HANTEK_ERR_INVALID_STATE;

        int rc = mock->bulk_generator(
            mock->bulk_generator_ctx,
            &mock->last_bulk_out,
            data,
            len);

        if (rc < 0)
            return rc;

        if ((size_t)rc > len)
            return HANTEK_ERR_PROTOCOL;

        return rc;
    }

    /*
     * Reject unexpected control requests
     * when strict mode is enabled.
     */

    if (mock->strict_control_responses)
        return HANTEK_ERR_INVALID_STATE;

    /* Preserve original default behavior. */

    if (len)
        memset(data, 0, len);

    return (int)len;
}


static int mock_control_out(
    void *ctx,
    uint8_t request,
    uint16_t value,
    const uint8_t *data,
    size_t len)
{
    transport_mock_t *mock = ctx;

    if (!data && len)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (len > MOCK_MAX_DATA)
        return HANTEK_ERR_BUFFER_TOO_SMALL;

    mock_call_t call = {
        .type = MOCK_CONTROL_OUT,
        .request = request,
        .value = value,
        .len = len
    };

    if (len)
        memcpy(call.data, data, len);

    return record_call(mock, &call);
}


static int mock_bulk_in(
    void *ctx,
    uint8_t *data,
    size_t len)
{
    transport_mock_t *mock = ctx;

    if ((!data && len) || len > INT_MAX)
        return HANTEK_ERR_INVALID_PARAMETER;

    mock_call_t call = {
        .type = MOCK_BULK_IN,
        .len = len
    };

    int ret = record_call(mock, &call);

    if (ret < 0)
        return ret;

    /* Return the next scripted response. */
    if (mock->response_next < mock->response_count) {

        const mock_response_t *response =
            &mock->responses[mock->response_next];

        if (response->len > len)
            return HANTEK_ERR_BUFFER_TOO_SMALL;

        if (response->len)
            memcpy(data, response->data, response->len);

        mock->response_next++;

        return (int)response->len;
    }

    /* Generate a response if configured. */

    if (mock->bulk_generator) {

        if (!mock->last_bulk_out_valid)
            return HANTEK_ERR_INVALID_STATE;

        int rc = mock->bulk_generator(
            mock->bulk_generator_ctx,
            &mock->last_bulk_out,
            data,
            len);

        if (rc < 0)
            return rc;

        if ((size_t)rc > len)
            return HANTEK_ERR_PROTOCOL;

        return rc;
    }

    /* Unexpected read in strict mode. */
    if (mock->strict_responses)
        return HANTEK_ERR_INVALID_STATE;

    /* Preserve the original default behavior. */
    if (len)
        memset(data, 0, len);

    return (int)len;
}


static int mock_bulk_out(
    void *ctx,
    const uint8_t *data,
    size_t len)
{
    transport_mock_t *mock = ctx;

    if (!data && len)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (len > MOCK_MAX_DATA)
        return HANTEK_ERR_BUFFER_TOO_SMALL;

    mock_call_t call = {
        .type = MOCK_BULK_OUT,
        .len = len
    };

    if (len)
        memcpy(call.data, data, len);

    int rc = record_call(mock, &call);

    if (rc == HANTEK_OK) {

       mock->last_bulk_out = call;
       mock->last_bulk_out_valid = true;
    }

    return rc; 
}


static void mock_delay(
    void *ctx,
    uint64_t ms)
{
    transport_mock_t *mock = ctx;

    mock_call_t call = {
        .type = MOCK_DELAY,
        .delay_ms = ms
    };

    mock->total_delay_ms += ms;

    (void)record_call(mock, &call);
}

static uint64_t mock_monotonic_ms(void *ctx)
{
    transport_mock_t *mock = ctx;

    return mock->total_delay_ms;
}

static const transport_ops_t mock_ops = {
    .control_in  = mock_control_in,
    .control_out = mock_control_out,
    .bulk_in     = mock_bulk_in,
    .bulk_out    = mock_bulk_out,
    .delay       = mock_delay,
    .monotonic_ms = mock_monotonic_ms
};


void transport_mock_init(
    transport_mock_t *mock)
{
    memset(mock, 0, sizeof(*mock));

    mock->fail_at = SIZE_MAX;
    mock->second_fail_at = SIZE_MAX;
}


transport_t transport_mock_get_transport(
    transport_mock_t *mock)
{
    return (transport_t){
        .ops = &mock_ops,
        .ctx = mock
    };
}


void transport_mock_set_failure(
    transport_mock_t *mock,
    size_t call_index,
    int error)
{
    mock->fail_at = call_index;
    mock->fail_error = error;
}

void transport_mock_set_second_failure(
    transport_mock_t *mock,
    size_t call_index,
    int error)
{
    mock->second_fail_at = call_index;
    mock->second_fail_error = error;
}

int transport_mock_queue_response(
    transport_mock_t *mock,
    const uint8_t *data,
    size_t len)
{
    if (!mock || (!data && len) || len > INT_MAX)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (mock->response_count >= MOCK_MAX_RESPONSES)
        return HANTEK_ERR_BUFFER_TOO_SMALL;

    mock->responses[mock->response_count++] =
        (mock_response_t){
            .data = data,
            .len = len
        };

    return HANTEK_OK;
}

int transport_mock_add_control_response(
    transport_mock_t *mock,
    uint8_t request,
    uint16_t value,
    const uint8_t *data,
    size_t len)
{
    if (!mock || (!data && len) || len > INT_MAX)
        return HANTEK_ERR_INVALID_PARAMETER;

    /* Reject duplicate request/value pairs. */

    for (size_t i = 0;
         i < mock->control_response_count;
         i++) {

        const mock_control_response_t *response =
            &mock->control_responses[i];

        if (response->request == request &&
            response->value == value)
            return HANTEK_ERR_INVALID_PARAMETER;
    }

    if (mock->control_response_count >=
        MOCK_MAX_CONTROL_RESPONSES)
        return HANTEK_ERR_BUFFER_TOO_SMALL;

    mock->control_responses[
        mock->control_response_count++] =
            (mock_control_response_t){
                .request = request,
                .value = value,
                .data = data,
                .len = len
            };

    return HANTEK_OK;
}


void transport_mock_set_control_strict(
    transport_mock_t *mock,
    bool enabled)
{
    mock->strict_control_responses = enabled;
}

void transport_mock_set_strict(
    transport_mock_t *mock,
    bool enabled)
{
    mock->strict_responses = enabled;
}

int transport_mock_set_trace_buffer(
    transport_mock_t *mock,
    mock_call_t *buffer,
    size_t capacity)
{
    if (!mock || (buffer == NULL) != (capacity == 0))
        return HANTEK_ERR_INVALID_PARAMETER;

    if (mock->call_count != 0)
        return HANTEK_ERR_INVALID_STATE;

    mock->trace_buffer = buffer;
    mock->trace_capacity = capacity;

    return HANTEK_OK;
}


const mock_call_t *transport_mock_trace(
    const transport_mock_t *mock)
{
    return mock->trace_buffer
        ? mock->trace_buffer : mock->calls;
}


void transport_mock_reset_trace(
    transport_mock_t *mock)
{
    mock->call_count = 0;

    mock->fail_at = SIZE_MAX;
    mock->fail_error = 0;

    mock->second_fail_at = SIZE_MAX;
    mock->second_fail_error = 0;
}

void transport_mock_set_bulk_generator(
    transport_mock_t *mock,
    mock_bulk_generator_t generator,
    void *ctx)
{
    mock->bulk_generator = generator;
    mock->bulk_generator_ctx = ctx;
}
