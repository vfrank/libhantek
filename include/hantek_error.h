
#ifndef HANTEK_ERROR_H
#define HANTEK_ERROR_H

typedef enum {
    HANTEK_OK                    = 0,
    HANTEK_ERR_NOT_FOUND         = -1000,
    HANTEK_ERR_INVALID_PARAMETER = -1001,
    HANTEK_ERR_PROTOCOL          = -1002,
    HANTEK_ERR_TIMEOUT           = -1003,
    HANTEK_ERR_OVERRUN           = -1004,
    HANTEK_ERR_BAD_CALIBRATION   = -1005,
    HANTEK_ERR_SHORT_WRITE       = -1006,
    HANTEK_ERR_BUFFER_TOO_SMALL  = -1007,
    HANTEK_ERR_INVALID_STATE     = -1008,
    HANTEK_ERR_NO_MEMORY         = -1009
} hantek_error_t;

#endif

