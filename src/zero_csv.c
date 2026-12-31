#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdbool.h>
#include <string.h>
#include <errno.h>
#include <math.h>
#include <ctype.h>
#include <locale.h>
#include <unistd.h>

#include "zero_csv.h"
#include "hantek_error.h"


#define CSV_LINE_SIZE 256
#define CSV_PATH_SIZE 4096

#define CSV_MAGIC "HANTEK_RUNTIME_ZERO,"
#define CSV_VERSION "3"
#define CSV_LEGACY_VERSION "2"

#define CSV_COLUMNS \
    "channel,mode,vdiv,bandwidth_limit,correction"

#define CSV_LEGACY_COLUMNS \
    "channel,mode,vdiv,correction"


static const char *const vdiv_names[] = {
    "2mV",
    "5mV",
    "10mV",
    "20mV",
    "50mV",
    "100mV",
    "200mV",
    "500mV",
    "1V",
    "2V",
    "5V",
    "10V"
};


static const uint8_t modes[] = {
    1, 2, 4
};


/*
 * Validate device serial number.
 */

static bool valid_serial(const char *serial)
{
    if (!serial)
        return false;

    size_t len = strlen(serial);

    if (len == 0 || len > 8)
        return false;

    for (size_t i = 0; i < len; i++) {

        if (!isalnum((unsigned char)serial[i]))
            return false;
    }

    return true;
}


/*
 * Read one complete text line.
 *
 * Returns:
 *   1 - line received
 *   0 - end of file
 *  <0 - error
 */

static int read_line(
    FILE *file,
    char *line,
    size_t capacity)
{
    size_t len = 0;

    int c;

    while ((c = fgetc(file)) != EOF) {

        if (c == '\n')
            break;

        if (c == '\0')
            return HANTEK_ERR_FILE_FORMAT;

        if (len >= capacity - 1)
            return HANTEK_ERR_FILE_FORMAT;

        line[len++] = (char)c;
    }

    if (ferror(file))
        return HANTEK_ERR_FILE_IO;

    if (c == EOF && len == 0)
        return 0;

    if (len > 0 && line[len - 1] == '\r')
        len--;

    line[len] = '\0';

    return 1;
}


/*
 * Read a mandatory header line.
 */

static int read_required_line(
    FILE *file,
    char *line,
    size_t capacity)
{
    int rc = read_line(file, line, capacity);

    if (rc < 0)
        return rc;

    if (rc == 0)
        return HANTEK_ERR_FILE_FORMAT;

    return HANTEK_OK;
}


/*
 * Parse signed 64-bit integer.
 */

static int parse_integer(
    const char *str,
    int64_t *value)
{
    if (!str || !*str || !value)
        return HANTEK_ERR_FILE_FORMAT;

    if (isspace((unsigned char)str[0]))
        return HANTEK_ERR_FILE_FORMAT;

    char *end;

    errno = 0;

    intmax_t result = strtoimax(
        str,
        &end,
        10);

    if (errno == ERANGE ||
        end == str ||
        *end != '\0' ||
        result < INT64_MIN ||
        result > INT64_MAX)

        return HANTEK_ERR_FILE_FORMAT;

    *value = (int64_t)result;

    return HANTEK_OK;
}


/*
 * Parse floating-point correction.
 */

static int parse_double(
    const char *str,
    double *value)
{
    if (!str || !*str || !value)
        return HANTEK_ERR_FILE_FORMAT;

    if (isspace((unsigned char)str[0]))
        return HANTEK_ERR_FILE_FORMAT;

    char *end;

    errno = 0;

    double result = strtod(str, &end);

    if (end == str ||
        *end != '\0' ||
        !isfinite(result))

        return HANTEK_ERR_FILE_FORMAT;

    /*
     * Accept representable subnormal values,
     * but reject underflow to zero.
     */

    if (errno == ERANGE && result == 0.0)
        return HANTEK_ERR_FILE_FORMAT;

    *value = result;

    return HANTEK_OK;
}


/*
 * Parse exactly 16 hexadecimal digits.
 */

static int parse_fingerprint(
    const char *str,
    uint64_t *fingerprint)
{
    if (!str || !fingerprint)
        return HANTEK_ERR_INVALID_PARAMETER;

    if (strlen(str) != 16)
        return HANTEK_ERR_FILE_FORMAT;

    uint64_t value = 0;

    for (unsigned i = 0; i < 16; i++) {

        unsigned digit;

        char c = str[i];

        if (c >= '0' && c <= '9') {

            digit = (unsigned)(c - '0');

        } else if (c >= 'a' && c <= 'f') {

            digit = (unsigned)(c - 'a') + 10;

        } else if (c >= 'A' && c <= 'F') {

            digit = (unsigned)(c - 'A') + 10;

        } else {

            return HANTEK_ERR_FILE_FORMAT;
        }

        value = (value << 4) | digit;
    }

    *fingerprint = value;

    return HANTEK_OK;
}


/*
 * Convert voltage range name to enumeration.
 */

static int parse_vdiv(
    const char *str,
    hantek_vdiv_t *vdiv)
{
    for (unsigned i = 0;
         i < HANTEK_VDIV_COUNT; i++) {

        if (strcmp(str, vdiv_names[i]) == 0) {

            *vdiv = (hantek_vdiv_t)i;

            return HANTEK_OK;
        }
    }

    return HANTEK_ERR_FILE_FORMAT;
}


/*
 * Split a correction record into the expected number of fields.
 *
 * The input line is modified.
 */

static int split_record(
    char *line,
    char **fields,
    unsigned count)
{
    fields[0] = line;

    for (unsigned i = 1; i < count; i++) {

        char *separator =
            strchr(fields[i - 1], ',');

        if (!separator)
            return HANTEK_ERR_FILE_FORMAT;

        *separator = '\0';

        fields[i] = separator + 1;
    }

    if (strchr(fields[count - 1], ','))
        return HANTEK_ERR_FILE_FORMAT;

    for (unsigned i = 0; i < count; i++) {

        if (fields[i][0] == '\0')
            return HANTEK_ERR_FILE_FORMAT;
    }

    return HANTEK_OK;
}


/*
 * Parse and insert one correction record.
 */

static int parse_record(
    char *line,
    bool legacy,
    hantek_zero_correction_t *zero)
{
    char *fields[5];
    unsigned count = legacy ? 4 : 5;

    int rc = split_record(line, fields, count);

    if (rc != HANTEK_OK)
        return rc;

    int64_t channel;
    int64_t mode;

    hantek_vdiv_t vdiv;

    double correction;

    rc = parse_integer(fields[0], &channel);

    if (rc != HANTEK_OK)
        return rc;

    rc = parse_integer(fields[1], &mode);

    if (rc != HANTEK_OK)
        return rc;

    rc = parse_vdiv(fields[2], &vdiv);

    if (rc != HANTEK_OK)
        return rc;

    /*
     * Version 2 was calibrated with bandwidth limiting off.
     * Never copy its coefficients into the BW ON entries.
     */
    bool bandwidth_limit = false;

    if (!legacy) {

        if (strcmp(fields[3], "0") == 0)
            bandwidth_limit = false;
        else if (strcmp(fields[3], "1") == 0)
            bandwidth_limit = true;
        else
            return HANTEK_ERR_FILE_FORMAT;
    }

    rc = parse_double(fields[count - 1], &correction);

    if (rc != HANTEK_OK)
        return rc;

    if (channel < 1 ||
        channel > HANTEK_MAX_CHANNELS)

        return HANTEK_ERR_FILE_FORMAT;

    if (mode != 1 && mode != 2 && mode != 4)
        return HANTEK_ERR_FILE_FORMAT;

    if (fabs(correction) > 255.0)
        return HANTEK_ERR_FILE_FORMAT;

    unsigned ch = (unsigned)(channel - 1);

    /*
     * Reject duplicate entries.
     */

    double existing;

    rc = hantek_zero_correction_get(
        zero,
        ch,
        vdiv,
        (uint8_t)mode,
        bandwidth_limit,
        &existing);

    if (rc == HANTEK_OK)
        return HANTEK_ERR_FILE_FORMAT;

    if (rc != HANTEK_ERR_INVALID_STATE)
        return rc;

    return hantek_zero_correction_set(
        zero,
        ch,
        vdiv,
        (uint8_t)mode,
        bandwidth_limit,
        correction);
}

static int zero_csv_save_impl(
    const char *filename,
    const char *serial,
    int64_t timestamp,
    uint64_t fingerprint,
    const hantek_zero_correction_t *zero)
{
    if (!filename ||
        !*filename ||
        !valid_serial(serial) ||
        timestamp <= 0 ||
        !zero)

        return HANTEK_ERR_INVALID_PARAMETER;

    if (hantek_zero_correction_count(zero) == 0)
        return HANTEK_ERR_INCOMPLETE_CALIBRATION;

    /*
     * Create temporary file in the same directory
     * as the destination file.
     */

    char temporary[CSV_PATH_SIZE];

    int n = snprintf(
        temporary,
        sizeof(temporary),
        "%s.tmp.XXXXXX",
        filename);

    if (n < 0 ||
        (size_t)n >= sizeof(temporary))

        return HANTEK_ERR_INVALID_PARAMETER;

    int fd = mkstemp(temporary);

    if (fd < 0)
        return HANTEK_ERR_FILE_IO;

    FILE *file = fdopen(fd, "w");

    if (!file) {

        close(fd);
        unlink(temporary);

        return HANTEK_ERR_FILE_IO;
    }

    int rc = HANTEK_OK;

    /*
     * Write version 3 header.
     */

    if (fprintf(file,

        CSV_MAGIC CSV_VERSION "\n"
        "serial,%s\n"
        "timestamp,%" PRId64 "\n"
        "baseline,%016" PRIx64 "\n"
        CSV_COLUMNS "\n",

        serial,
        timestamp,
        fingerprint) < 0) {

        rc = HANTEK_ERR_FILE_IO;

        goto cleanup;
    }

    /*
     * Write valid correction entries.
     */

    for (unsigned m = 0;
         m < HANTEK_ADC_MODE_COUNT; m++) {

        uint8_t mode = modes[m];

        for (unsigned v = 0;
             v < HANTEK_VDIV_COUNT; v++) {

            for (unsigned ch = 0;
                 ch < HANTEK_MAX_CHANNELS; ch++) {

                for (unsigned bw = 0;
                     bw < HANTEK_BW_MODE_COUNT; bw++) {

                    double correction;

                    int result =
                        hantek_zero_correction_get(
                            zero,
                            ch,
                            (hantek_vdiv_t)v,
                            mode,
                            bw != 0,
                            &correction);

                    if (result ==
                        HANTEK_ERR_INVALID_STATE)

                        continue;

                    if (result != HANTEK_OK) {

                        rc = result;

                        goto cleanup;
                    }

                    if (!isfinite(correction) ||
                        fabs(correction) > 255.0) {

                        rc = HANTEK_ERR_BAD_CALIBRATION;

                        goto cleanup;
                    }

                    if (fprintf(file,
                        "%u,%u,%s,%u,%.17g\n",

                        ch + 1,
                        (unsigned)mode,
                        vdiv_names[v],
                        bw,
                        correction) < 0) {

                        rc = HANTEK_ERR_FILE_IO;

                        goto cleanup;
                    }
                }
            }
        }
    }

    /*
     * Flush C library buffers.
     */

    if (fflush(file) != 0) {

        rc = HANTEK_ERR_FILE_IO;

        goto cleanup;
    }

    /*
     * Synchronize file contents with storage.
     */

    if (fsync(fd) != 0) {

        rc = HANTEK_ERR_FILE_IO;

        goto cleanup;
    }

cleanup:

    /*
     * fclose() also closes fd.
     */

    if (fclose(file) != 0 &&
        rc == HANTEK_OK)

        rc = HANTEK_ERR_FILE_IO;

    /*
     * Replace destination only after successful
     * writing, synchronization and closing.
     */

    if (rc == HANTEK_OK) {

        if (rename(temporary, filename) != 0)
            rc = HANTEK_ERR_FILE_IO;
    }

    /*
     * Remove incomplete temporary file.
     */

    if (rc != HANTEK_OK)
        unlink(temporary);

    return rc;
}

static int zero_csv_load_impl(
    const char *filename,
    const char *expected_serial,
    uint64_t expected_fingerprint,
    int64_t *timestamp,
    hantek_zero_correction_t *zero)
{
    if (!filename ||
        !*filename ||
        !valid_serial(expected_serial) ||
        !timestamp ||
        !zero)

        return HANTEK_ERR_INVALID_PARAMETER;

    FILE *file = fopen(filename, "r");

    if (!file)
        return HANTEK_ERR_FILE_IO;

    /*
     * Temporary calibration table.
     *
     * The caller's table must remain unchanged
     * until the entire file has been validated.
     */

    hantek_zero_correction_t pending;

    hantek_zero_correction_init(&pending);

    int64_t stored_timestamp = 0;

    uint64_t stored_fingerprint;

    char line[CSV_LINE_SIZE];

    int rc;

    /*
     * Read and verify format identifier.
     */

    rc = read_required_line(
        file,
        line,
        sizeof(line));

    if (rc != HANTEK_OK)
        goto cleanup;

    if (strncmp(
        line,
        CSV_MAGIC,
        sizeof(CSV_MAGIC) - 1) != 0) {

        rc = HANTEK_ERR_FILE_FORMAT;

        goto cleanup;
    }

    /*
     * Verify format version.
     */

    const char *version = line + sizeof(CSV_MAGIC) - 1;
    bool legacy = strcmp(version, CSV_LEGACY_VERSION) == 0;

    if (!legacy && strcmp(version, CSV_VERSION) != 0) {

        rc = HANTEK_ERR_UNSUPPORTED_VERSION;

        goto cleanup;
    }

    /*
     * Read and verify serial number.
     */

    rc = read_required_line(
        file,
        line,
        sizeof(line));

    if (rc != HANTEK_OK)
        goto cleanup;

    if (strncmp(line, "serial,", 7) != 0 ||
        !valid_serial(line + 7)) {

        rc = HANTEK_ERR_FILE_FORMAT;

        goto cleanup;
    }

    if (strcmp(
        line + 7,
        expected_serial) != 0) {

        rc = HANTEK_ERR_SERIAL_MISMATCH;

        goto cleanup;
    }

    /*
     * Read calibration timestamp.
     */

    rc = read_required_line(
        file,
        line,
        sizeof(line));

    if (rc != HANTEK_OK)
        goto cleanup;

    if (strncmp(line, "timestamp,", 10) != 0) {

        rc = HANTEK_ERR_FILE_FORMAT;

        goto cleanup;
    }

    rc = parse_integer(
        line + 10,
        &stored_timestamp);

    if (rc != HANTEK_OK)
        goto cleanup;

    if (stored_timestamp <= 0) {

        rc = HANTEK_ERR_FILE_FORMAT;

        goto cleanup;
    }

    /*
     * Read baseline fingerprint.
     */

    rc = read_required_line(
        file,
        line,
        sizeof(line));

    if (rc != HANTEK_OK)
        goto cleanup;

    if (strncmp(line, "baseline,", 9) != 0) {

        rc = HANTEK_ERR_FILE_FORMAT;

        goto cleanup;
    }

    rc = parse_fingerprint(
        line + 9,
        &stored_fingerprint);

    if (rc != HANTEK_OK)
        goto cleanup;

    /*
     * Verify baseline compatibility.
     */

    if (stored_fingerprint !=
        expected_fingerprint) {

        rc = HANTEK_ERR_BASELINE_MISMATCH;

        goto cleanup;
    }

    /*
     * Verify CSV column header.
     */

    rc = read_required_line(
        file,
        line,
        sizeof(line));

    if (rc != HANTEK_OK)
        goto cleanup;

    if (strcmp(line, legacy ? CSV_LEGACY_COLUMNS : CSV_COLUMNS) != 0) {

        rc = HANTEK_ERR_FILE_FORMAT;

        goto cleanup;
    }

    /*
     * Read correction records.
     */

    for (;;) {

        rc = read_line(
            file,
            line,
            sizeof(line));

        if (rc < 0)
            goto cleanup;

        if (rc == 0)
            break;

        rc = parse_record(
            line,
            legacy,
            &pending);

        if (rc != HANTEK_OK)
            goto cleanup;
    }

    /*
     * At least one valid correction is required.
     */

    if (hantek_zero_correction_count(
        &pending) == 0) {

        rc = HANTEK_ERR_INCOMPLETE_CALIBRATION;

        goto cleanup;
    }

    rc = HANTEK_OK;

cleanup:

    if (fclose(file) != 0 &&
        rc == HANTEK_OK)

        rc = HANTEK_ERR_FILE_IO;

    /*
     * Transactional commit.
     *
     * Neither output is modified on failure.
     */

    if (rc == HANTEK_OK) {

        *zero = pending;

        *timestamp = stored_timestamp;
    }

    return rc;
}

/*
 * CSV uses the C numeric format irrespective of the application's locale.
 *
 * A temporary thread-local C locale covers both strtod() and fprintf().
 * No process-wide setlocale() call is made. The caller's previous locale
 * is restored on every return, including error paths.
 */
static int enter_csv_locale(
    locale_t *csv_locale,
    locale_t *previous_locale)
{
    *csv_locale = newlocale(
        LC_NUMERIC_MASK, "C", (locale_t)0);

    if (!*csv_locale)
        return HANTEK_ERR_FILE_IO;

    *previous_locale = uselocale(*csv_locale);

    if (!*previous_locale) {

        freelocale(*csv_locale);

        return HANTEK_ERR_FILE_IO;
    }

    return HANTEK_OK;
}


static void leave_csv_locale(
    locale_t csv_locale,
    locale_t previous_locale)
{
    /*
     * previous_locale was returned by uselocale() and remains owned
     * by the caller. It may also be LC_GLOBAL_LOCALE.
     */
    uselocale(previous_locale);
    freelocale(csv_locale);
}


int hantek_zero_csv_save(
    const char *filename,
    const char *serial,
    int64_t timestamp,
    uint64_t fingerprint,
    const hantek_zero_correction_t *zero)
{
    locale_t csv_locale, previous_locale;

    int rc = enter_csv_locale(
        &csv_locale, &previous_locale);

    if (rc != HANTEK_OK)
        return rc;

    rc = zero_csv_save_impl(
        filename, serial, timestamp, fingerprint, zero);

    leave_csv_locale(csv_locale, previous_locale);

    return rc;
}


int hantek_zero_csv_load(
    const char *filename,
    const char *expected_serial,
    uint64_t expected_fingerprint,
    int64_t *timestamp,
    hantek_zero_correction_t *zero)
{
    locale_t csv_locale, previous_locale;

    int rc = enter_csv_locale(
        &csv_locale, &previous_locale);

    if (rc != HANTEK_OK)
        return rc;

    rc = zero_csv_load_impl(
        filename, expected_serial, expected_fingerprint,
        timestamp, zero);

    leave_csv_locale(csv_locale, previous_locale);

    return rc;
}
