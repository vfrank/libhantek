#include <libusb.h>

#include "hantek_error.h"


const char *hantek_strerror(int error)
{
    switch (error) {

    case HANTEK_OK:
        return "Success";

    case HANTEK_ERR_NOT_FOUND:
        return "Hantek device not found";

    case HANTEK_ERR_INVALID_PARAMETER:
        return "Invalid parameter";

    case HANTEK_ERR_PROTOCOL:
        return "Device protocol error";

    case HANTEK_ERR_TIMEOUT:
        return "Acquisition timeout";

    case HANTEK_ERR_OVERRUN:
        return "Buffer overrun";

    case HANTEK_ERR_BAD_CALIBRATION:
        return "Invalid calibration data";

    case HANTEK_ERR_SHORT_WRITE:
        return "Incomplete data transfer";

    case HANTEK_ERR_BUFFER_TOO_SMALL:
        return "Buffer too small";

    case HANTEK_ERR_INVALID_STATE:
        return "Invalid device state";

    case HANTEK_ERR_NO_MEMORY:
        return "Memory allocation failed";

    case HANTEK_ERR_FILE_IO:
        return "File I/O error";

    case HANTEK_ERR_FILE_FORMAT:
        return "Invalid file format";

    case HANTEK_ERR_INCOMPLETE_CALIBRATION:
        return "Incomplete calibration data";

    case HANTEK_ERR_SERIAL_MISMATCH:
        return "Device serial number mismatch";

    case HANTEK_ERR_UNSUPPORTED_VERSION:
        return "Unsupported file version";

    case HANTEK_ERR_BASELINE_MISMATCH:
        return "Calibration baseline mismatch";

    case LIBUSB_ERROR_IO:
    case LIBUSB_ERROR_INVALID_PARAM:
    case LIBUSB_ERROR_ACCESS:
    case LIBUSB_ERROR_NO_DEVICE:
    case LIBUSB_ERROR_NOT_FOUND:
    case LIBUSB_ERROR_BUSY:
    case LIBUSB_ERROR_TIMEOUT:
    case LIBUSB_ERROR_OVERFLOW:
    case LIBUSB_ERROR_PIPE:
    case LIBUSB_ERROR_INTERRUPTED:
    case LIBUSB_ERROR_NO_MEM:
    case LIBUSB_ERROR_NOT_SUPPORTED:
    case LIBUSB_ERROR_OTHER:
        return libusb_error_name(error);

    default:
        return "Unknown error";
    }
}
