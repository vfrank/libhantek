#include <stdint.h>
#include <string.h>
#include <float.h>
#include <math.h>

#include "calibration_fingerprint.h"
#include "scaling.h"
#include "hantek_error.h"


#define FNV_OFFSET_BASIS UINT64_C(14695981039346656037)
#define FNV_PRIME        UINT64_C(1099511628211)

#define BASELINE_VERSION 1


_Static_assert(
    sizeof(double) == sizeof(uint64_t),
    "64-bit double required");

_Static_assert(
    DBL_MANT_DIG == 53 &&
    DBL_MAX_EXP == 1024 &&
    FLT_RADIX == 2,
    "IEEE 754 binary64 required");


static uint64_t hash_byte(
    uint64_t hash,
    uint8_t value)
{
    hash ^= value;
    hash *= FNV_PRIME;

    return hash;
}


static uint64_t hash_uint64(
    uint64_t hash,
    uint64_t value)
{
    /*
     * Explicit little-endian serialization.
     */

    for (unsigned i = 0; i < 8; i++) {

        hash = hash_byte(
            hash,
            (uint8_t)(value & UINT64_C(0xFF)));

        value >>= 8;
    }

    return hash;
}


static uint64_t hash_double(
    uint64_t hash,
    double value)
{
    uint64_t bits;

    /*
     * Normalize negative zero.
     */

    if (value == 0.0)
        value = 0.0;

    memcpy(&bits, &value, sizeof(bits));

    return hash_uint64(hash, bits);
}

int hantek_calibration_fingerprint(
    const hantek_vertical_calibration_table_t *table,
    uint64_t *fingerprint)
{
    if (!table || !fingerprint)
        return HANTEK_ERR_INVALID_PARAMETER;

    static const uint8_t modes[] = {
        1, 2, 4
    };

    uint64_t hash = FNV_OFFSET_BASIS;

    /*
     * Identify the baseline algorithm.
     */

    hash = hash_byte(hash, BASELINE_VERSION);

    /*
     * Runtime correction operating conditions.
     */

    hantek_channel_config_t cfg = {
        .enabled = true,
        .position = 128,
        .coupling = HANTEK_COUPLING_DC,
        .bandwidth_limit = false
    };

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS; ch++) {

        for (unsigned v = 0;
             v < HANTEK_VDIV_COUNT; v++) {

            cfg.vdiv = (hantek_vdiv_t)v;

            for (unsigned m = 0;
                 m < HANTEK_ADC_MODE_COUNT; m++) {

                uint8_t mode = modes[m];

                const hantek_vertical_calibration_t *entry =
                    hantek_vertical_calibration_get(
                        table,
                        ch,
                        cfg.vdiv,
                        mode);

                hantek_scaling_t scaling;

                int rc = hantek_scaling_init_calibrated(
                    &scaling,
                    &cfg,
                    mode,
                    entry);

                if (rc != HANTEK_OK)
                    return rc;

                if (!isfinite(scaling.zero_code))
                    return HANTEK_ERR_BAD_CALIBRATION;

                /*
                 * Include the entry identity.
                 */

                hash = hash_byte(hash, (uint8_t)ch);
                hash = hash_byte(hash, (uint8_t)v);
                hash = hash_byte(hash, mode);

                /*
                 * Hash the effective static zero.
                 */

                hash = hash_double(
                    hash,
                    scaling.zero_code);
            }
        }
    }

    *fingerprint = hash;

    return HANTEK_OK;
}

