#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

#include "transport_mock.h"
#include "protocol.h"
#include "config.h"
#include "acquisition.h"
#include "hantek_error.h"


#define CHECK(expr)                                      \
    do {                                                 \
        if (!(expr)) {                                   \
            fprintf(stderr,                              \
                    "%s:%d: CHECK failed: %s\n",          \
                    __FILE__, __LINE__, #expr);           \
            exit(EXIT_FAILURE);                          \
        }                                                \
    } while (0)


static void prepare_config(hantek_config_t *cfg)
{
    *cfg = (hantek_config_t){
        .timebase = 15,
        .buffer_len = HANTEK_BUFFER_LEN,

        .trigger = {
            .source = 0,
            .level = 153,
            .sweep = HANTEK_TRIGGER_AUTO,
            .slope = HANTEK_TRIGGER_RISING,
            .horizontal_position_percent = 50.0
        }
    };

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {
        cfg->channels[ch] = (hantek_channel_config_t){
            .enabled = (ch == 0),
            .vdiv = HANTEK_VDIV_100MV,
            .coupling = HANTEK_COUPLING_DC,
            .bandwidth_limit = false,
            .position = 128
        };
    }
}


static void test_triggered_capture(void)
{
    static transport_mock_t mock;

    static uint8_t waveform[HANTEK_BUFFER_LEN];
    static uint8_t buffer[HANTEK_BUFFER_LEN];

    static const uint8_t state_response[512] = {
        0x03, 0xC4
    };

    static const uint8_t status_response[512] = {
        0xA8, 0x08,
        0xB8, 0x10
    };

    hantek_protocol_t proto;
    hantek_config_t cfg;
    hantek_frame_t frame;

    transport_mock_init(&mock);
    transport_mock_set_strict(&mock, true);

    prepare_config(&cfg);

    /* Generate a synthetic rising edge. */
    for (size_t i = 0; i < sizeof(waveform); i++) {
        waveform[i] = (i < 2048) ? 128 : 182;
    }

    CHECK(transport_mock_queue_response(
        &mock,
        state_response,
        sizeof(state_response)) == HANTEK_OK);

    CHECK(transport_mock_queue_response(
        &mock,
        status_response,
        sizeof(status_response)) == HANTEK_OK);

    CHECK(transport_mock_queue_response(
        &mock,
        waveform,
        sizeof(waveform)) == HANTEK_OK);

    CHECK(hantek_protocol_init(
        &proto,
        transport_mock_get_transport(&mock))
        == HANTEK_OK);

    CHECK(hantek_acquisition_capture(
        &proto,
        &cfg,
        buffer,
        sizeof(buffer),
        2000,
        &frame) == HANTEK_OK);

    /* Verify frame metadata. */

    CHECK(frame.state == 0xC403);
    CHECK(frame.triggered);
    CHECK(frame.channel_mask == 0x01);
    CHECK(frame.stride == 1);

    CHECK(frame.data == buffer);
    CHECK(frame.data_len == 4096);
    CHECK(frame.sample_count == 4096);
    CHECK(frame.skip_samples == 0);

    CHECK(frame.sample_interval_ns == 800.0);

    CHECK(frame.trigger_address == 0x08A8);
    CHECK(frame.end_address == 0x10B8);
    CHECK(frame.start_address == 0x00B8);

    CHECK(frame.trigger_sample == 2048);

    /* Verify waveform data. */

    for (uint32_t i = 0; i < frame.sample_count; i++) {
        uint8_t sample;

        CHECK(hantek_frame_get_sample(
            &frame, 0, i, &sample) == HANTEK_OK);

        CHECK(sample == waveform[i]);
    }

    /* All scripted responses must be consumed. */

    CHECK(mock.response_next == mock.response_count);
    CHECK(mock.response_count == 3);

    printf("test_triggered_capture: PASS\n");
}

static void test_untriggered_capture(void)
{
    static transport_mock_t mock;

    static uint8_t waveform[HANTEK_BUFFER_LEN];
    static uint8_t buffer[HANTEK_BUFFER_LEN];

    static const uint8_t state_response[512] = {
        0x02, 0xC4
    };

    static const uint8_t status_response[512] = {
        0x00, 0x00,
        0xB8, 0x10
    };

    hantek_protocol_t proto;
    hantek_config_t cfg;
    hantek_frame_t frame;

    transport_mock_init(&mock);
    transport_mock_set_strict(&mock, true);

    prepare_config(&cfg);

    /* Generate recognizable sample values. */
    for (size_t i = 0; i < sizeof(waveform); i++) {
        waveform[i] = (uint8_t)(i % 256);
    }

    CHECK(transport_mock_queue_response(
        &mock,
        state_response,
        sizeof(state_response)) == HANTEK_OK);

    CHECK(transport_mock_queue_response(
        &mock,
        status_response,
        sizeof(status_response)) == HANTEK_OK);

    CHECK(transport_mock_queue_response(
        &mock,
        waveform,
        sizeof(waveform)) == HANTEK_OK);

    CHECK(hantek_protocol_init(
        &proto,
        transport_mock_get_transport(&mock))
        == HANTEK_OK);

    CHECK(hantek_acquisition_capture(
        &proto,
        &cfg,
        buffer,
        sizeof(buffer),
        2000,
        &frame) == HANTEK_OK);

    /* Verify frame metadata. */

    CHECK(frame.state == 0xC402);
    CHECK(!frame.triggered);

    CHECK(frame.channel_mask == 0x01);
    CHECK(frame.stride == 1);

    CHECK(frame.data == buffer);
    CHECK(frame.data_len == HANTEK_BUFFER_LEN);

    CHECK(frame.skip_samples == 16);
    CHECK(frame.sample_count == 4080);

    CHECK(frame.start_address == 0);
    CHECK(frame.trigger_sample == 0);

    CHECK(frame.sample_interval_ns == 800.0);

    /* Verify sample extraction with offset. */

    for (uint32_t i = 0; i < frame.sample_count; i++) {
        uint8_t sample;

        CHECK(hantek_frame_get_sample(
            &frame, 0, i, &sample) == HANTEK_OK);

        CHECK(sample == waveform[i + 16]);
    }

    CHECK(mock.response_next == mock.response_count);

    printf("test_untriggered_capture: PASS\n");
}

static void test_channel_mask(uint8_t mask)
{
    static transport_mock_t mock;

    static uint8_t waveform[HANTEK_MAX_FRAME_BYTES];
    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];

    static const uint8_t state_response[512] = {
        0x03, 0xC4
    };

    uint8_t status_response[512] = {0};

    hantek_protocol_t proto;
    hantek_config_t cfg;
    hantek_frame_t frame;

    transport_mock_init(&mock);
    transport_mock_set_strict(&mock, true);

    prepare_config(&cfg);

    unsigned count = 0;

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {
        cfg.channels[ch].enabled =
            (mask & (1u << ch)) != 0;

        if (cfg.channels[ch].enabled) {
            if (count == 0)
                cfg.trigger.source = ch;

            count++;
        }
    }

    CHECK(count > 0);

    unsigned stride = (count >= 3) ? 4 : count;

    size_t bytes = HANTEK_BUFFER_LEN * stride;

    /* Prepare synthetic buffer addresses. */

    uint16_t start_address = 0x0100;

    uint16_t end_address =
        start_address + bytes;

    uint16_t trigger_address =
        start_address + 2048 * stride;

    status_response[0] = trigger_address & 0xFF;
    status_response[1] = trigger_address >> 8;

    status_response[2] = end_address & 0xFF;
    status_response[3] = end_address >> 8;

    /* Generate interleaved waveform data. */

    for (uint32_t i = 0; i < HANTEK_BUFFER_LEN; i++) {

        unsigned offset = 0;

        for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {

            if (stride < 4 && !cfg.channels[ch].enabled)
                continue;

            waveform[i * stride + offset] =
                (uint8_t)(ch * 64 + i % 64);

            offset++;
        }

        CHECK(offset == stride);
    }

    CHECK(transport_mock_queue_response(
        &mock,
        state_response,
        sizeof(state_response)) == HANTEK_OK);

    CHECK(transport_mock_queue_response(
        &mock,
        status_response,
        sizeof(status_response)) == HANTEK_OK);

    CHECK(transport_mock_queue_response(
        &mock,
        waveform,
        bytes) == HANTEK_OK);

    CHECK(hantek_protocol_init(
        &proto,
        transport_mock_get_transport(&mock))
        == HANTEK_OK);

    CHECK(hantek_acquisition_capture(
        &proto,
        &cfg,
        buffer,
        sizeof(buffer),
        2000,
        &frame) == HANTEK_OK);

    /* Verify frame metadata. */

    CHECK(frame.triggered);
    CHECK(frame.channel_mask == mask);
    CHECK(frame.stride == stride);
    CHECK(frame.data_len == bytes);
    CHECK(frame.sample_count == HANTEK_BUFFER_LEN);
    CHECK(frame.skip_samples == 0);

    CHECK(frame.start_address == start_address);
    CHECK(frame.end_address == end_address);
    CHECK(frame.trigger_address == trigger_address);

    CHECK(frame.trigger_sample == 2048);
    CHECK(frame.sample_interval_ns == 800.0);

    /* Verify every sample of every enabled channel. */

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {

        if (!cfg.channels[ch].enabled)
            continue;

        for (uint32_t i = 0; i < frame.sample_count; i++) {

            uint8_t sample;

            uint8_t expected =
                (uint8_t)(ch * 64 + i % 64);

            CHECK(hantek_frame_get_sample(
                &frame, ch, i, &sample) == HANTEK_OK);

            CHECK(sample == expected);
        }
    }

    /* Disabled channels must be inaccessible. */

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {

        if (cfg.channels[ch].enabled)
            continue;

        uint8_t sample;

        CHECK(hantek_frame_get_sample(
            &frame, ch, 0, &sample) < 0);
    }

    /* Out-of-range sample index. */

    uint8_t sample;

    CHECK(hantek_frame_get_sample(
        &frame,
        cfg.trigger.source,
        frame.sample_count,
        &sample) < 0);

    CHECK(mock.response_next == mock.response_count);

    printf("test_channel_mask(0x%02X): PASS\n",
           (unsigned)mask);
}

static void test_partial_reads(void)
{
    static transport_mock_t mock;

    static uint8_t waveform[HANTEK_BUFFER_LEN];
    static uint8_t buffer[HANTEK_BUFFER_LEN];

    static const uint8_t state_response[512] = {
        0x03, 0xC4
    };

    static const uint8_t status_response[512] = {
        0xA8, 0x08,
        0xB8, 0x10
    };

    hantek_protocol_t proto;
    hantek_config_t cfg;
    hantek_frame_t frame;

    transport_mock_init(&mock);
    transport_mock_set_strict(&mock, true);

    prepare_config(&cfg);

    /* Generate a nontrivial waveform pattern. */

    for (size_t i = 0; i < sizeof(waveform); i++) {
        waveform[i] = (uint8_t)(
            (i * 37u + i / 256u) & 0xFFu
        );

        buffer[i] = 0;
    }

    CHECK(transport_mock_queue_response(
        &mock,
        state_response,
        sizeof(state_response)) == HANTEK_OK);

    CHECK(transport_mock_queue_response(
        &mock,
        status_response,
        sizeof(status_response)) == HANTEK_OK);

    /* First partial transfer. */

    CHECK(transport_mock_queue_response(
        &mock,
        waveform,
        1024) == HANTEK_OK);

    /* Second partial transfer. */

    CHECK(transport_mock_queue_response(
        &mock,
        waveform + 1024,
        2048) == HANTEK_OK);

    /* Final partial transfer. */

    CHECK(transport_mock_queue_response(
        &mock,
        waveform + 3072,
        1024) == HANTEK_OK);

    CHECK(hantek_protocol_init(
        &proto,
        transport_mock_get_transport(&mock))
        == HANTEK_OK);

    CHECK(hantek_acquisition_capture(
        &proto,
        &cfg,
        buffer,
        sizeof(buffer),
        2000,
        &frame) == HANTEK_OK);

    /* Verify frame metadata. */

    CHECK(frame.triggered);
    CHECK(frame.data == buffer);
    CHECK(frame.data_len == HANTEK_BUFFER_LEN);
    CHECK(frame.sample_count == HANTEK_BUFFER_LEN);
    CHECK(frame.skip_samples == 0);

    /* Verify complete waveform reconstruction. */

    for (uint32_t i = 0; i < frame.sample_count; i++) {
        uint8_t sample;

        CHECK(hantek_frame_get_sample(
            &frame, 0, i, &sample) == HANTEK_OK);

        CHECK(sample == waveform[i]);
    }

    /* Verify all responses were consumed. */

    CHECK(mock.response_count == 5);
    CHECK(mock.response_next == 5);

    /* Verify requested bulk transfer lengths. */

    static const size_t expected_lengths[] = {
        512,    /* State response */
        512,    /* Buffer status response */
        4096,   /* First waveform request */
        3072,   /* Second waveform request */
        1024    /* Final waveform request */
    };

    size_t read_count = 0;

    for (size_t i = 0; i < mock.call_count; i++) {

        if (mock.calls[i].type != MOCK_BULK_IN)
            continue;

        CHECK(read_count < 5);

        CHECK(mock.calls[i].len ==
              expected_lengths[read_count]);

        read_count++;
    }

    CHECK(read_count == 5);

    printf("test_partial_reads: PASS\n");
}

static void test_buffer_wraparound(void)
{
    static transport_mock_t mock;

    static uint8_t waveform[HANTEK_BUFFER_LEN];
    static uint8_t buffer[HANTEK_BUFFER_LEN];

    static const uint8_t state_response[512] = {
        0x03, 0xC4
    };

    static const uint8_t status_response[512] = {
        0x00, 0x00,  /* Trigger address: 0x0000 */
        0x00, 0x08   /* End address:     0x0800 */
    };

    hantek_protocol_t proto;
    hantek_config_t cfg;
    hantek_frame_t frame;

    transport_mock_init(&mock);
    transport_mock_set_strict(&mock, true);

    prepare_config(&cfg);

    for (size_t i = 0; i < sizeof(waveform); i++) {
        waveform[i] = (uint8_t)(
            (i * 37u + i / 256u) & 0xFFu
        );
    }

    CHECK(transport_mock_queue_response(
        &mock,
        state_response,
        sizeof(state_response)) == HANTEK_OK);

    CHECK(transport_mock_queue_response(
        &mock,
        status_response,
        sizeof(status_response)) == HANTEK_OK);

    CHECK(transport_mock_queue_response(
        &mock,
        waveform,
        sizeof(waveform)) == HANTEK_OK);

    CHECK(hantek_protocol_init(
        &proto,
        transport_mock_get_transport(&mock))
        == HANTEK_OK);

    CHECK(hantek_acquisition_capture(
        &proto,
        &cfg,
        buffer,
        sizeof(buffer),
        2000,
        &frame) == HANTEK_OK);

    /* Verify circular address calculation. */

    CHECK(frame.triggered);

    CHECK(frame.trigger_address == 0x0000);
    CHECK(frame.end_address == 0x0800);
    CHECK(frame.start_address == 0xF800);

    CHECK(frame.sample_count == HANTEK_BUFFER_LEN);
    CHECK(frame.trigger_sample == 2048);
    CHECK(frame.skip_samples == 0);

    /* Verify waveform integrity. */

    for (uint32_t i = 0; i < frame.sample_count; i++) {

        uint8_t sample;

        CHECK(hantek_frame_get_sample(
            &frame, 0, i, &sample) == HANTEK_OK);

        CHECK(sample == waveform[i]);
    }

    /* Verify the SET_READ_ADDRESS command. */

    unsigned address_command_count = 0;

    for (size_t i = 0; i < mock.call_count; i++) {

        const mock_call_t *call = &mock.calls[i];

        if (call->type != MOCK_BULK_OUT)
            continue;

        if (call->len == 0 || call->data[0] != 0x0E)
            continue;

        CHECK(call->len == 4);

        CHECK(call->data[0] == 0x0E);
        CHECK(call->data[1] == 0x00);
        CHECK(call->data[2] == 0x00);
        CHECK(call->data[3] == 0xF8);

        address_command_count++;
    }

    CHECK(address_command_count == 1);

    CHECK(mock.response_next == mock.response_count);

    printf("test_buffer_wraparound: PASS\n");
}

static void test_zero_length_read(void)
{
    static transport_mock_t mock;

    static uint8_t waveform[1024];
    static uint8_t buffer[HANTEK_BUFFER_LEN];

    static const uint8_t state_response[512] = {
        0x03, 0xC4
    };

    static const uint8_t status_response[512] = {
        0xA8, 0x08,
        0xB8, 0x10
    };

    hantek_protocol_t proto;
    hantek_config_t cfg;
    hantek_frame_t frame;

    transport_mock_init(&mock);
    transport_mock_set_strict(&mock, true);

    prepare_config(&cfg);

    CHECK(transport_mock_queue_response(
        &mock,
        state_response,
        sizeof(state_response)) == HANTEK_OK);

    CHECK(transport_mock_queue_response(
        &mock,
        status_response,
        sizeof(status_response)) == HANTEK_OK);

    /* First successful partial read. */

    CHECK(transport_mock_queue_response(
        &mock,
        waveform,
        sizeof(waveform)) == HANTEK_OK);

    /* Simulate a zero-length bulk response. */

    CHECK(transport_mock_queue_response(
        &mock,
        NULL,
        0) == HANTEK_OK);

    CHECK(hantek_protocol_init(
        &proto,
        transport_mock_get_transport(&mock))
        == HANTEK_OK);

    int rc = hantek_acquisition_capture(
        &proto,
        &cfg,
        buffer,
        sizeof(buffer),
        2000,
        &frame);

    CHECK(rc == HANTEK_ERR_PROTOCOL);

    /* No valid frame should be returned. */

    CHECK(frame.data == NULL);
    CHECK(frame.data_len == 0);
    CHECK(frame.sample_count == 0);

    CHECK(mock.response_next == 4);

    /* Verify that acquisition was stopped. */

    const mock_call_t *last_bulk_out = NULL;

    for (size_t i = 0; i < mock.call_count; i++) {
        if (mock.calls[i].type == MOCK_BULK_OUT) {
            last_bulk_out = &mock.calls[i];
        }
    }

    CHECK(last_bulk_out != NULL);
    CHECK(last_bulk_out->len == 4);

    CHECK(last_bulk_out->data[0] == 0x03);
    CHECK(last_bulk_out->data[1] == 0x00);
    CHECK(last_bulk_out->data[2] == 0x04);
    CHECK(last_bulk_out->data[3] == 0x00);

    printf("test_zero_length_read: PASS\n");
}

static void test_communication_error(void)
{
    static transport_mock_t mock;

    static uint8_t waveform[HANTEK_BUFFER_LEN];
    static uint8_t buffer[HANTEK_BUFFER_LEN];

    static const uint8_t state_response[512] = {
        0x03, 0xC4
    };

    static const uint8_t status_response[512] = {
        0xA8, 0x08,
        0xB8, 0x10
    };

    hantek_protocol_t proto;
    hantek_config_t cfg;
    hantek_frame_t frame;

    const int transport_error = -4;

    transport_mock_init(&mock);
    transport_mock_set_strict(&mock, true);

    prepare_config(&cfg);

    CHECK(transport_mock_queue_response(
        &mock,
        state_response,
        sizeof(state_response)) == HANTEK_OK);

    CHECK(transport_mock_queue_response(
        &mock,
        status_response,
        sizeof(status_response)) == HANTEK_OK);

    CHECK(transport_mock_queue_response(
        &mock,
        waveform,
        sizeof(waveform)) == HANTEK_OK);

    CHECK(hantek_protocol_init(
        &proto,
        transport_mock_get_transport(&mock))
        == HANTEK_OK);

    /*
     * Perform a successful acquisition first
     * to identify the waveform read call.
     */

    CHECK(hantek_acquisition_capture(
        &proto,
        &cfg,
        buffer,
        sizeof(buffer),
        2000,
        &frame) == HANTEK_OK);

    size_t fail_at = SIZE_MAX;

    for (size_t i = 0; i < mock.call_count; i++) {

        if (mock.calls[i].type == MOCK_BULK_IN &&
            mock.calls[i].len == sizeof(waveform)) {

            fail_at = i;
            break;
        }
    }

    CHECK(fail_at != SIZE_MAX);

    /* Reset mock and repeat with an injected error. */

    transport_mock_init(&mock);
    transport_mock_set_strict(&mock, true);

    CHECK(transport_mock_queue_response(
        &mock,
        state_response,
        sizeof(state_response)) == HANTEK_OK);

    CHECK(transport_mock_queue_response(
        &mock,
        status_response,
        sizeof(status_response)) == HANTEK_OK);

    CHECK(transport_mock_queue_response(
        &mock,
        waveform,
        sizeof(waveform)) == HANTEK_OK);

    transport_mock_set_failure(
        &mock, fail_at, transport_error);

    CHECK(hantek_protocol_init(
        &proto,
        transport_mock_get_transport(&mock))
        == HANTEK_OK);

    int rc = hantek_acquisition_capture(
        &proto,
        &cfg,
        buffer,
        sizeof(buffer),
        2000,
        &frame);

    /* Original transport error must be preserved. */

    CHECK(rc == transport_error);

    /* Previous successful frame must be invalidated. */

    CHECK(frame.data == NULL);
    CHECK(frame.data_len == 0);
    CHECK(frame.sample_count == 0);

    /* Failed read must not consume the response. */

    CHECK(mock.response_next == 2);

    /* Verify the recovery command. */

    const mock_call_t *last_bulk_out = NULL;

    for (size_t i = 0; i < mock.call_count; i++) {

        if (mock.calls[i].type == MOCK_BULK_OUT) {
            last_bulk_out = &mock.calls[i];
        }
    }

    CHECK(last_bulk_out != NULL);
    CHECK(last_bulk_out->len == 4);

    CHECK(last_bulk_out->data[0] == 0x03);
    CHECK(last_bulk_out->data[1] == 0x00);
    CHECK(last_bulk_out->data[2] == 0x04);
    CHECK(last_bulk_out->data[3] == 0x00);

    printf("test_communication_error: PASS\n");
}

static void test_acquisition_timeout(void)
{
    static transport_mock_t mock;
    static uint8_t buffer[HANTEK_BUFFER_LEN];

    /*
     * Neither TRIGGERED nor DATA_READY
     * flags are set.
     */
    static const uint8_t state_response[512] = {
        0x00, 0xC4
    };

    hantek_protocol_t proto;
    hantek_config_t cfg;
    hantek_frame_t frame;

    const uint32_t timeout_ms = 100;

    transport_mock_init(&mock);
    transport_mock_set_strict(&mock, true);

    prepare_config(&cfg);

    cfg.trigger.sweep = HANTEK_TRIGGER_NORMAL;

    /*
     * Queue six identical state responses:
     * t = 0, 20, 40, 60, 80, 100 ms.
     */
    for (unsigned i = 0; i < 6; i++) {

        CHECK(transport_mock_queue_response(
            &mock,
            state_response,
            sizeof(state_response)) == HANTEK_OK);
    }

    CHECK(hantek_protocol_init(
        &proto,
        transport_mock_get_transport(&mock))
        == HANTEK_OK);

    int rc = hantek_acquisition_capture(
        &proto,
        &cfg,
        buffer,
        sizeof(buffer),
        timeout_ms,
        &frame);

    /* Verify timeout result. */

    CHECK(rc == HANTEK_ERR_TIMEOUT);

    /* No valid frame must be returned. */

    CHECK(frame.data == NULL);
    CHECK(frame.data_len == 0);
    CHECK(frame.sample_count == 0);

    /* Verify virtual elapsed time. */

    CHECK(mock.total_delay_ms == timeout_ms);

    /* Verify all six state responses were consumed. */

    CHECK(mock.response_next == 6);

    unsigned state_queries = 0;
    unsigned delay_calls = 0;

    const mock_call_t *last_bulk_out = NULL;

    for (size_t i = 0; i < mock.call_count; i++) {

        const mock_call_t *call = &mock.calls[i];

        if (call->type == MOCK_DELAY) {

            CHECK(call->delay_ms ==
                  HANTEK_POLL_INTERVAL_MS);

            delay_calls++;
        }

        if (call->type == MOCK_BULK_OUT) {

            last_bulk_out = call;

            CHECK(call->len > 0);

            if (call->data[0] == 0x06)
                state_queries++;

            /*
             * Buffer status, read address and
             * waveform readback must not be requested.
             */
            CHECK(call->data[0] != 0x0D);
            CHECK(call->data[0] != 0x0E);
            CHECK(call->data[0] != 0x05);
        }
    }

    CHECK(state_queries == 6);
    CHECK(delay_calls == 5);

    /* Verify STOP command. */

    CHECK(last_bulk_out != NULL);
    CHECK(last_bulk_out->len == 4);

    CHECK(last_bulk_out->data[0] == 0x03);
    CHECK(last_bulk_out->data[1] == 0x00);
    CHECK(last_bulk_out->data[2] == 0x04);
    CHECK(last_bulk_out->data[3] == 0x00);

    printf("test_acquisition_timeout: PASS\n");
}

int main(void)
{
    test_triggered_capture();
    test_untriggered_capture();

    for (uint8_t mask = 1; mask <= 0x0F; mask++) {
       test_channel_mask(mask);
    }

    test_partial_reads();
    test_zero_length_read();
    test_buffer_wraparound();
    test_communication_error();
    test_acquisition_timeout();

    printf("All acquisition tests passed\n");

    return EXIT_SUCCESS;
}
