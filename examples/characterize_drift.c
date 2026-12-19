#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <time.h>
#include <errno.h>

#include "hantek.h"
#include "hantek_error.h"

#define CAPTURE_REPEATS     5
#define CAPTURE_TIMEOUT_MS  2000

#define PERIOD_SEC          30
#define DURATION_SEC        7200

static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];

static const struct {
    hantek_vdiv_t vdiv;
    const char *name;
} ranges[] = {
    { HANTEK_VDIV_2MV,   "2mV"   }
    //{ HANTEK_VDIV_2MV,   "2mV"   },
    //{ HANTEK_VDIV_5MV,   "5mV"   },
    //{ HANTEK_VDIV_10MV,  "10mV"  },
    //{ HANTEK_VDIV_100MV, "100mV" }
};

#define RANGE_COUNT \
    (sizeof(ranges) / sizeof(ranges[0]))

typedef struct {
    uint64_t count;

    double mean;
    double stddev;

    uint8_t min;
    uint8_t max;

    double zero_code;
    double volts_per_count;

} measurement_t;


/* Monotonic clock in seconds. */

static double monotonic_sec(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        perror("clock_gettime");
        exit(EXIT_FAILURE);
    }

    return (double)ts.tv_sec +
           (double)ts.tv_nsec * 1e-9;
}


/* Wait until an absolute monotonic timestamp. */

static void wait_until(double deadline)
{
    struct timespec ts;

    ts.tv_sec = (time_t)deadline;

    ts.tv_nsec = (long)(
        (deadline - (double)ts.tv_sec) * 1e9
    );

    int rc;

    do {
        rc = clock_nanosleep(
            CLOCK_MONOTONIC,
            TIMER_ABSTIME,
            &ts,
            NULL);
    } while (rc == EINTR);

    if (rc != 0) {
        fprintf(stderr,
            "clock_nanosleep error: %d\n", rc);

        exit(EXIT_FAILURE);
    }
}


/* Acquire and calculate raw ADC statistics. */

static int measure(
    hantek_device_t *device,
    measurement_t *result)
{
    hantek_frame_t frame;

    double sum = 0.0;
    double sum_sq = 0.0;

    *result = (measurement_t){
        .min = 255,
        .max = 0
    };

    /* Discard settling capture. */

    int rc = hantek_capture(
        device,
        buffer,
        sizeof(buffer),
        CAPTURE_TIMEOUT_MS,
        &frame);

    if (rc != HANTEK_OK)
        return rc;

    /* Measurement captures. */

    for (unsigned n = 0;
         n < CAPTURE_REPEATS;
         n++) {

        rc = hantek_capture(
            device,
            buffer,
            sizeof(buffer),
            CAPTURE_TIMEOUT_MS,
            &frame);

        if (rc != HANTEK_OK)
            return rc;

        for (uint32_t i = 0;
             i < frame.sample_count;
             i++) {

            uint8_t sample;

            rc = hantek_frame_get_sample(
                &frame,
                0,
                i,
                &sample);

            if (rc != HANTEK_OK)
                return rc;

            sum += sample;
            sum_sq += (double)sample * sample;

            if (sample < result->min)
                result->min = sample;

            if (sample > result->max)
                result->max = sample;

            result->count++;
        }
    }

    if (result->count == 0)
        return HANTEK_ERR_PROTOCOL;

    result->mean = sum / result->count;

    double variance =
        sum_sq / result->count -
        result->mean * result->mean;

    result->stddev =
        sqrt(fmax(0.0, variance));

    result->zero_code =
        frame.scaling[0].zero_code;

    result->volts_per_count =
        frame.scaling[0].volts_per_count;

    return HANTEK_OK;
}


/* Configure and measure one voltage range. */

static int measure_range(
    hantek_device_t *device,
    //hantek_config_t *cfg,
    unsigned range,
    unsigned cycle,
    double start_time)
{
    //cfg->channels[0].vdiv =
    //    ranges[range].vdiv;

    //int rc = hantek_configure(device, cfg);

    //if (rc != HANTEK_OK)
    //    return rc;

    measurement_t measurement;

    double t_begin = monotonic_sec();

    int rc = measure(device, &measurement);

    double t_end = monotonic_sec();

    if (rc != HANTEK_OK)
        return rc;

    /* Timestamp at the middle of measurement. */

    double elapsed =
        (t_begin + t_end) * 0.5 - start_time;

    double residual =
        measurement.mean -
        measurement.zero_code;

    double residual_mv =
        residual *
        measurement.volts_per_count *
        1000.0;

    bool saturated =
        measurement.min == 0 ||
        measurement.max == 255;

    printf(
        "%u,%.6f,%s,%llu,"
        "%.9f,%.9f,%u,%u,"
        "%.9f,%.9f,"
        "%.9f,%.9f,%u\n",

        cycle,
        elapsed,
        ranges[range].name,

        (unsigned long long)measurement.count,

        measurement.mean,
        measurement.stddev,

        (unsigned)measurement.min,
        (unsigned)measurement.max,

        measurement.zero_code,
        measurement.volts_per_count,

        residual,
        residual_mv,

        (unsigned)saturated);

    fflush(stdout);

    fprintf(stderr,
        "Cycle %3u | %7.1f s | %5s | "
        "ADC=%10.5f | residual=%+9.5f\n",

        cycle,
        elapsed,
        ranges[range].name,
        measurement.mean,
        residual);

    return HANTEK_OK;
}


int main(int argc, char **argv)
{
    if (argc != 2) {

        fprintf(stderr,
            "Usage: %s offset_coefficients.csv\n",
            argv[0]);

        return EXIT_FAILURE;
    }

    double start_time = monotonic_sec();

    hantek_device_t *device = NULL;

    hantek_device_info_t info;
    hantek_config_t cfg;

    unsigned completed = 0;

    int rc = hantek_create(&device);

    if (rc != HANTEK_OK)
        goto cleanup;

    rc = hantek_open(device);

    if (rc != HANTEK_OK)
        goto cleanup;

    rc = hantek_get_info(device, &info);

    if (rc != HANTEK_OK)
        goto cleanup;

    fprintf(stderr, "Device: %s\n", info.name);
    fprintf(stderr, "Serial: %s\n", info.serial);

    rc = hantek_load_offset_calibration(
        device,
        argv[1]);

    if (rc != HANTEK_OK)
        goto cleanup;

    rc = hantek_config_default(&cfg);

    if (rc != HANTEK_OK)
        goto cleanup;

    cfg.timebase = 15;

    for (unsigned ch = 0;
         ch < HANTEK_MAX_CHANNELS;
         ch++) {

        cfg.channels[ch].enabled = (ch == 0);
    }

    cfg.channels[0].position = 128;

    cfg.channels[0].coupling =
        HANTEK_COUPLING_DC;

    cfg.trigger.source = 0;
    cfg.trigger.level = 128;
    cfg.trigger.sweep = HANTEK_TRIGGER_AUTO;

    cfg.channels[0].vdiv = HANTEK_VDIV_2MV;

    rc = hantek_configure(device, &cfg);

    if (rc != HANTEK_OK)
       goto cleanup;

    printf(
        "cycle,elapsed_sec,vdiv,samples,"
        "mean,stddev,min,max,"
        "zero_code,volts_per_count,"
        "residual,residual_mv,saturated\n");

    fflush(stdout);

    fprintf(stderr,
        "Starting drift characterization\n");

    fprintf(stderr,
        "Duration: %u seconds\n",
        (unsigned)DURATION_SEC);

    fprintf(stderr,
        "Period: %u seconds\n",
        (unsigned)PERIOD_SEC);

    /*
     * Use a separate schedule origin so that
     * device initialization does not shorten
     * the measurement schedule.
     */

    double schedule_start = monotonic_sec();

    unsigned cycles =
        DURATION_SEC / PERIOD_SEC + 1;

    for (unsigned cycle = 0;
         cycle < cycles;
         cycle++) {

        double deadline =
            schedule_start +
            (double)cycle * PERIOD_SEC;

        wait_until(deadline);

        for (unsigned range = 0;
             range < RANGE_COUNT;
             range++) {

            rc = measure_range(
                device,
                //&cfg,
                range,
                cycle,
                start_time);

            if (rc != HANTEK_OK)
                goto cleanup;

            completed++;
        }
    }

cleanup:

    if (device != NULL)
        hantek_destroy(device);

    if (rc != HANTEK_OK) {

        fprintf(stderr,
            "Error: %d after %u measurements\n",
            rc,
            completed);

        return EXIT_FAILURE;
    }

    fprintf(stderr,
        "Completed: %u measurements\n",
        completed);

    return EXIT_SUCCESS;
}
