#ifndef HANTEK_TYPES_H
#define HANTEK_TYPES_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* Device capabilities */

#define HANTEK_MAX_CHANNELS   4
#define HANTEK_BUFFER_LEN     4096
#define HANTEK_TIMEBASE_COUNT 36

#define HANTEK_VDIV_COUNT 12
#define HANTEK_ADC_MODE_COUNT 3
#define HANTEK_BW_MODE_COUNT 2

#define HANTEK_MAX_FRAME_BYTES \
    (HANTEK_BUFFER_LEN * HANTEK_MAX_CHANNELS)

#define HANTEK_INFO_LEN 71

typedef struct {
    double zero_code;
    double volts_per_count;
} hantek_scaling_t;

/* Vertical configuration */

typedef enum {
    HANTEK_VDIV_2MV = 0,
    HANTEK_VDIV_5MV,
    HANTEK_VDIV_10MV,
    HANTEK_VDIV_20MV,
    HANTEK_VDIV_50MV,
    HANTEK_VDIV_100MV,
    HANTEK_VDIV_200MV,
    HANTEK_VDIV_500MV,
    HANTEK_VDIV_1V,
    HANTEK_VDIV_2V,
    HANTEK_VDIV_5V,
    HANTEK_VDIV_10V
} hantek_vdiv_t;


typedef enum {
    HANTEK_COUPLING_DC,
    HANTEK_COUPLING_AC
} hantek_coupling_t;


/* Trigger configuration */

typedef enum {
    HANTEK_TRIGGER_AUTO,
    HANTEK_TRIGGER_NORMAL
} hantek_trigger_sweep_t;


typedef enum {
    HANTEK_TRIGGER_RISING,
    HANTEK_TRIGGER_FALLING
} hantek_trigger_slope_t;


/* Channel configuration */

typedef struct {
    bool enabled;
    hantek_vdiv_t vdiv;
    hantek_coupling_t coupling;
    bool bandwidth_limit;
    uint8_t position;
} hantek_channel_config_t;


/* Trigger configuration */

typedef struct {
    uint8_t source;
    uint8_t level;

    hantek_trigger_sweep_t sweep;
    hantek_trigger_slope_t slope;

    double horizontal_position_percent;
} hantek_trigger_config_t;


/* Complete acquisition configuration */

typedef struct {
    hantek_channel_config_t
        channels[HANTEK_MAX_CHANNELS];

    uint8_t timebase;

    hantek_trigger_config_t trigger;

    uint32_t buffer_len;
} hantek_config_t;


/* Device information */

typedef struct {
    uint8_t raw[HANTEK_INFO_LEN];
    size_t raw_len;

    char name[9];
    char pcb_version[7];
    char serial[9];

    uint32_t pcb_revision;
} hantek_device_info_t;


/* Acquired waveform descriptor */

typedef struct {
    uint8_t *data;
    size_t data_len;

    uint8_t channel_mask;
    uint8_t stride;

    uint32_t sample_count;
    uint32_t skip_samples;

    double sample_interval_ns;

    bool triggered;
    uint32_t trigger_sample;

    uint16_t state;
    uint16_t trigger_address;
    uint16_t end_address;
    uint16_t start_address;

    /* Vertical scaling coefficients */

    hantek_scaling_t scaling[HANTEK_MAX_CHANNELS];
} hantek_frame_t;

typedef struct {
    uint64_t sample_count;

    unsigned frame_count;

    double mean;
    double stddev;

    double min;
    double max;

    double frame_mean_stddev;

    double static_zero;
    double correction;

    bool saturated;
    bool valid;

} hantek_zero_result_t;


typedef struct {
    hantek_zero_result_t results
        [HANTEK_MAX_CHANNELS]
        [HANTEK_VDIV_COUNT];

    uint8_t mode;

    unsigned completed_ranges;

    int calibration_status;
    int restore_status;

    bool committed;

} hantek_zero_report_t;


/* Full calibration result for one correction-table key. */
typedef struct {
    uint64_t sample_count;
    unsigned measurements;

    double correction;
    double min_correction;
    double max_correction;

    bool saturated;
    bool valid;
} hantek_zero_full_result_t;


typedef struct {
    /* Mode index: 0 = 1, 1 = 2, 2 = 4.
     * BW index: 0 = OFF, 1 = ON.
     */
    hantek_zero_full_result_t results
        [HANTEK_MAX_CHANNELS]
        [HANTEK_VDIV_COUNT]
        [HANTEK_ADC_MODE_COUNT]
        [HANTEK_BW_MODE_COUNT];

    uint64_t processed_samples;

    unsigned completed_configurations;
    unsigned valid_coefficients;
    unsigned saturated_coefficients;

    int calibration_status;
    int restore_status;

    bool restore_attempted;
    bool committed;
} hantek_zero_full_report_t;


/* Coverage of the currently loaded runtime zero correction table. */
typedef struct {
    unsigned valid_coefficients;
    unsigned total_coefficients;

    /* Mode index: 0 = 1, 1 = 2, 2 = 4.
     * BW index: 0 = OFF, 1 = ON.
     * Each cell counts up to HANTEK_MAX_CHANNELS * HANTEK_VDIV_COUNT.
     */
    unsigned valid_by_mode_bw
        [HANTEK_ADC_MODE_COUNT]
        [HANTEK_BW_MODE_COUNT];

    /* Stored table timestamp (Unix seconds); 0 if empty or unknown.
     * Partial updates may preserve an older timestamp.
     */
    int64_t timestamp;
} hantek_zero_status_t;


#endif /* HANTEK_TYPES_H */
