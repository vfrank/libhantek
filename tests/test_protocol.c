
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "protocol.h"
#include "transport_mock.h"
#include "hantek_error.h"


#define CHECK(condition)                           \
    do {                                           \
        if (!(condition)) {                        \
            fprintf(stderr,                        \
                    "%s:%d: CHECK failed: %s\n",    \
                    __FILE__, __LINE__,             \
                    #condition);                   \
            exit(EXIT_FAILURE);                    \
        }                                          \
    } while (0)


static void test_timebase(void)
{
    transport_mock_t mock;
    hantek_protocol_t proto;

    transport_mock_init(&mock);

    CHECK(hantek_protocol_init(
        &proto,
        transport_mock_get_transport(&mock)
    ) == HANTEK_OK);

    CHECK(hantek_protocol_set_timebase(
        &proto, 15
    ) == HANTEK_OK);

    CHECK(mock.call_count == 3);

    const uint8_t expected_preamble[] = {
        0x0F, 0x03, 0x03, 0x03, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00
    };

    const uint8_t expected_command[] = {
        0x0F, 0x00, 0x63,
        0x00, 0x00, 0x00
    };

    /* Preamble */

    CHECK(mock.calls[0].type ==
          MOCK_CONTROL_OUT);

    CHECK(mock.calls[0].request == 0xB3);
    CHECK(mock.calls[0].value == 0);

    CHECK(mock.calls[0].len ==
          sizeof(expected_preamble));

    CHECK(memcmp(
        mock.calls[0].data,
        expected_preamble,
        sizeof(expected_preamble)
    ) == 0);

    /* Readiness request */

    CHECK(mock.calls[1].type ==
          MOCK_CONTROL_IN);

    CHECK(mock.calls[1].request == 0xB2);
    CHECK(mock.calls[1].value == 0);
    CHECK(mock.calls[1].len == 10);

    /* Timebase command */

    CHECK(mock.calls[2].type ==
          MOCK_BULK_OUT);

    CHECK(mock.calls[2].len ==
          sizeof(expected_command));

    CHECK(memcmp(
        mock.calls[2].data,
        expected_command,
        sizeof(expected_command)
    ) == 0);

    CHECK(proto.packet_size == 512);
    CHECK(mock.total_delay_ms == 0);

    printf("test_timebase: PASS\n");
}


static void test_transport_failure(void)
{
    transport_mock_t mock;
    hantek_protocol_t proto;

    /* Fail each transaction in turn. */

    for (size_t i = 0; i < 3; i++) {

        transport_mock_init(&mock);

        CHECK(hantek_protocol_init(
            &proto,
            transport_mock_get_transport(&mock)
        ) == HANTEK_OK);

        transport_mock_set_failure(
            &mock, i, -4
        );

        CHECK(hantek_protocol_set_timebase(
            &proto, 15
        ) == -4);

        CHECK(mock.call_count == i + 1);
    }

    printf("test_transport_failure: PASS\n");
}


static void test_invalid_timebase(void)
{
    transport_mock_t mock;
    hantek_protocol_t proto;

    transport_mock_init(&mock);

    CHECK(hantek_protocol_init(
        &proto,
        transport_mock_get_transport(&mock)
    ) == HANTEK_OK);

    CHECK(hantek_protocol_set_timebase(
        &proto, 36
    ) == HANTEK_ERR_INVALID_PARAMETER);

    CHECK(mock.call_count == 0);

    printf("test_invalid_timebase: PASS\n");
}


int main(void)
{
    test_timebase();
    test_transport_failure();
    test_invalid_timebase();

    printf("All protocol tests passed\n");

    return EXIT_SUCCESS;
}

