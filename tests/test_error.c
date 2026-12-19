#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hantek.h"


#define CHECK(condition)                              \
    do {                                              \
        if (!(condition)) {                           \
            fprintf(stderr,                           \
                "FAIL: %s:%d: %s\n",                  \
                __FILE__, __LINE__, #condition);       \
            exit(EXIT_FAILURE);                       \
        }                                             \
    } while (0)


static void test_library_errors(void)
{
    static const struct {
        int code;
        const char *message;
    } cases[] = {
        { HANTEK_OK,
          "Success" },

        { HANTEK_ERR_NOT_FOUND,
          "Hantek device not found" },

        { HANTEK_ERR_INVALID_PARAMETER,
          "Invalid parameter" },

        { HANTEK_ERR_PROTOCOL,
          "Device protocol error" },

        { HANTEK_ERR_TIMEOUT,
          "Acquisition timeout" },

        { HANTEK_ERR_OVERRUN,
          "Buffer overrun" },

        { HANTEK_ERR_BAD_CALIBRATION,
          "Invalid calibration data" },

        { HANTEK_ERR_SHORT_WRITE,
          "Incomplete data transfer" },

        { HANTEK_ERR_BUFFER_TOO_SMALL,
          "Buffer too small" },

        { HANTEK_ERR_INVALID_STATE,
          "Invalid device state" },

        { HANTEK_ERR_NO_MEMORY,
          "Memory allocation failed" },

        { HANTEK_ERR_FILE_IO,
          "File I/O error" },

        { HANTEK_ERR_FILE_FORMAT,
          "Invalid file format" },

        { HANTEK_ERR_INCOMPLETE_CALIBRATION,
          "Incomplete calibration data" },

        { HANTEK_ERR_SERIAL_MISMATCH,
          "Device serial number mismatch" },

        { HANTEK_ERR_UNSUPPORTED_VERSION,
          "Unsupported file version" },

        { HANTEK_ERR_BASELINE_MISMATCH,
          "Calibration baseline mismatch" }
    };

    for (size_t i = 0;
         i < sizeof(cases) / sizeof(cases[0]);
         i++) {

        const char *message =
            hantek_strerror(cases[i].code);

        CHECK(message != NULL);

        CHECK(strcmp(
            message,
            cases[i].message) == 0);
    }

    printf("PASS: library errors (%zu cases)\n",
        sizeof(cases) / sizeof(cases[0]));
}


static void test_usb_errors(void)
{
    CHECK(strcmp(
        hantek_strerror(-4),
        "LIBUSB_ERROR_NO_DEVICE") == 0);

    CHECK(strcmp(
        hantek_strerror(-7),
        "LIBUSB_ERROR_TIMEOUT") == 0);

    CHECK(strcmp(
        hantek_strerror(-3),
        "LIBUSB_ERROR_ACCESS") == 0);

    puts("PASS: USB errors");
}


static void test_unknown_errors(void)
{
    CHECK(strcmp(
        hantek_strerror(-9999),
        "Unknown error") == 0);

    CHECK(strcmp(
        hantek_strerror(12345),
        "Unknown error") == 0);

    puts("PASS: unknown errors");
}


int main(void)
{
    test_library_errors();
    test_usb_errors();
    test_unknown_errors();

    puts("All error description tests passed");

    return EXIT_SUCCESS;
}
