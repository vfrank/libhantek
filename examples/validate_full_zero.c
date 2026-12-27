#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>
#include <locale.h>

#include "hantek.h"

#define CAPTURE_TIMEOUT_MS 2000u
#define BW_COUNT 2u
#define CONFIG_COUNT 360u
#define COMPARISON_COUNT 576u
#define KEY_COUNT (HANTEK_MAX_CHANNELS * HANTEK_VDIV_COUNT * \
                   HANTEK_ADC_MODE_COUNT * BW_COUNT)
#define SCALING_TOLERANCE 1e-9

static const char *const vdiv_names[HANTEK_VDIV_COUNT] = {
    "2mV", "5mV", "10mV", "20mV", "50mV", "100mV",
    "200mV", "500mV", "1V", "2V", "5V", "10V"
};

static const uint8_t modes[] = {1, 2, 4};
static const uint8_t timebases[] = {3, 7, 15};

typedef struct {
    bool valid;
    double correction;
} coefficient_t;

typedef struct {
    unsigned mode_index, vdiv, bw;
    uint8_t mask;
    hantek_scaling_t reference[HANTEK_MAX_CHANNELS];
    hantek_scaling_t corrected[HANTEK_MAX_CHANNELS];
} validation_case_t;

typedef struct {
    uint64_t count, sum, sum_sq;
    uint8_t min, max;
} samples_t;

typedef struct {
    unsigned count, saturated, improved, within_one;
    double sum_before_sq, sum_after_sq;
    double max_before, max_after;
} summary_t;

static uint8_t waveform[HANTEK_MAX_FRAME_BYTES];
static validation_case_t cases[CONFIG_COUNT];
static coefficient_t coefficients[HANTEK_MAX_CHANNELS][HANTEK_VDIV_COUNT]
                                 [HANTEK_ADC_MODE_COUNT][BW_COUNT];

static unsigned enabled_count(uint8_t mask)
{
    unsigned n = 0;
    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++)
        if (mask & (1u << ch))
            n++;
    return n;
}

static bool selected_mask(unsigned m, uint8_t mask)
{
    unsigned n = enabled_count(mask);

    if (m == 0)
        return n == 1;
    if (m == 1)
        return n == 1 || n == 2;

    return mask == 0x0F;
}

/* Construct exactly the configuration used for both scaling queries
 * and subsequent hardware acquisition. */
static hantek_config_t make_config(const hantek_config_t *base,
                                  const validation_case_t *c)
{
    hantek_config_t cfg = *base;
    cfg.timebase = timebases[c->mode_index];
    cfg.buffer_len = HANTEK_BUFFER_LEN;
    cfg.trigger.level = 128;
    cfg.trigger.sweep = HANTEK_TRIGGER_AUTO;
    cfg.trigger.slope = HANTEK_TRIGGER_RISING;
    cfg.trigger.horizontal_position_percent = 50.0;

    bool first = true;
    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {
        hantek_channel_config_t *cc = &cfg.channels[ch];
        cc->enabled = (c->mask & (1u << ch)) != 0;
        cc->position = 128;
        cc->coupling = HANTEK_COUPLING_DC;
        cc->vdiv = (hantek_vdiv_t)c->vdiv;
        cc->bandwidth_limit = c->bw != 0;

        if (cc->enabled && first) {
            cfg.trigger.source = (uint8_t)ch;
            first = false;
        }
    }

    return cfg;
}

/* The library already validates the CSV, serial and baseline fingerprint.
 * Independently read the expected coefficients from its v3 file to check
 * that every key exists and that the loaded scaling uses the correct key.
 * This reader targets files written by full_zero, not legacy versions. */
static int read_expected(const char *filename)
{
    FILE *file = fopen(filename, "r");
    if (!file)
        return HANTEK_ERR_FILE_IO;

    int rc = HANTEK_ERR_BAD_CALIBRATION;
    char line[256];
    unsigned count = 0;

    if (!fgets(line, sizeof(line), file) ||
        strcmp(line, "HANTEK_RUNTIME_ZERO,3\n") != 0)
        goto done;

    for (unsigned i = 0; i < 3; i++)
        if (!fgets(line, sizeof(line), file) || !strchr(line, '\n'))
            goto done;

    if (!fgets(line, sizeof(line), file) ||
        strcmp(line, "channel,mode,vdiv,bandwidth_limit,correction\n") != 0)
        goto done;

    while (fgets(line, sizeof(line), file)) {
        unsigned ch, mode, bw, m, v;
        char range[16];
        double correction;
        int used = 0;

        if (!strchr(line, '\n') ||
            sscanf(line, "%u,%u,%15[^,],%u,%lf%n",
                   &ch, &mode, range, &bw, &correction, &used) != 5 ||
            strcmp(line + used, "\n") != 0 ||
            ch == 0 || ch > HANTEK_MAX_CHANNELS ||
            bw >= BW_COUNT || !isfinite(correction))
            goto done;

        for (m = 0; m < HANTEK_ADC_MODE_COUNT; m++)
            if (modes[m] == mode)
                break;
        for (v = 0; v < HANTEK_VDIV_COUNT; v++)
            if (strcmp(vdiv_names[v], range) == 0)
                break;

        if (m == HANTEK_ADC_MODE_COUNT || v == HANTEK_VDIV_COUNT)
            goto done;

        coefficient_t *entry = &coefficients[ch - 1][v][m][bw];
        if (entry->valid)
            goto done;

        entry->valid = true;
        entry->correction = correction;
        count++;
    }

    if (ferror(file))
        rc = HANTEK_ERR_FILE_IO;
    else if (count == KEY_COUNT)
        rc = HANTEK_OK;

done:
    if (fclose(file) != 0 && rc == HANTEK_OK)
        rc = HANTEK_ERR_FILE_IO;
    return rc;
}

static bool scaling_valid(const hantek_scaling_t *s)
{
    return isfinite(s->zero_code) && isfinite(s->volts_per_count) &&
           s->volts_per_count > 0.0;
}

static bool gain_equal(double a, double b)
{
    return fabs(a - b) <= 1e-12 * fmax(fabs(a), fabs(b));
}

/* No hardware configuration or acquisition is needed in this pass. */
static int collect_reference(hantek_device_t *device,
                             const hantek_config_t *base)
{
    unsigned n = 0;
    for (unsigned m = 0; m < HANTEK_ADC_MODE_COUNT; m++)
        for (unsigned v = 0; v < HANTEK_VDIV_COUNT; v++)
            for (unsigned bw = 0; bw < BW_COUNT; bw++)
                for (uint8_t mask = 1; mask <= 0x0F; mask++) {
                    if (!selected_mask(m, mask))
                        continue;
                    if (n >= CONFIG_COUNT)
                        return HANTEK_ERR_INVALID_STATE;

                    validation_case_t *c = &cases[n++];
                    c->mode_index = m;
                    c->vdiv = v;
                    c->bw = bw;
                    c->mask = mask;

                    hantek_config_t cfg = make_config(base, c);
                    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {
                        if (!cfg.channels[ch].enabled)
                            continue;
                        int rc = hantek_get_scaling(
                            device, &cfg, ch, &c->reference[ch]);
                        if (rc != HANTEK_OK)
                            return rc;
                        if (!scaling_valid(&c->reference[ch]))
                            return HANTEK_ERR_BAD_CALIBRATION;
                    }
                }

    return n == CONFIG_COUNT ? HANTEK_OK : HANTEK_ERR_INVALID_STATE;
}

/* Check every configuration, including alternative routing masks. */
static int verify_scaling(hantek_device_t *device,
                          const hantek_config_t *base)
{
    double max_error = 0.0;
    unsigned comparisons = 0;

    for (unsigned i = 0; i < CONFIG_COUNT; i++) {
        validation_case_t *c = &cases[i];
        hantek_config_t cfg = make_config(base, c);

        for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {
            if (!cfg.channels[ch].enabled)
                continue;

            int rc = hantek_get_scaling(device, &cfg, ch, &c->corrected[ch]);
            if (rc != HANTEK_OK)
                return rc;

            const hantek_scaling_t *a = &c->reference[ch];
            const hantek_scaling_t *b = &c->corrected[ch];
            const coefficient_t *entry =
                &coefficients[ch][c->vdiv][c->mode_index][c->bw];

            double error = fabs(b->zero_code - a->zero_code -
                                entry->correction);

            if (!entry->valid || !scaling_valid(b) ||
                !isfinite(error) || error > SCALING_TOLERANCE ||
                !gain_equal(a->volts_per_count, b->volts_per_count)) {
                fprintf(stderr, "Scaling mismatch: CH%u %s mode=%u "
                        "BW=%u mask=0x%02X\n", ch + 1,
                        vdiv_names[c->vdiv], (unsigned)modes[c->mode_index],
                        c->bw, (unsigned)c->mask);
                return HANTEK_ERR_BAD_CALIBRATION;
            }

            max_error = fmax(max_error, error);
            comparisons++;
        }
    }

    fprintf(stderr, "Verified scaling comparisons: %u / %u\n"
                    "Maximum scaling error: %.12g counts\n",
            comparisons, COMPARISON_COUNT, max_error);

    return comparisons == COMPARISON_COUNT
        ? HANTEK_OK : HANTEK_ERR_INVALID_STATE;
}

static void add_sample(samples_t *s, uint8_t sample)
{
    if (s->count == 0 || sample < s->min)
        s->min = sample;
    if (s->count == 0 || sample > s->max)
        s->max = sample;
    s->count++;
    s->sum += sample;
    s->sum_sq += (uint64_t)sample * sample;
}

static void add_comparison(summary_t *s, double before, double after,
                           bool saturated)
{
    if (saturated) {
        s->saturated++;
        return;
    }

    s->count++;
    s->sum_before_sq += before * before;
    s->sum_after_sq += after * after;
    s->max_before = fmax(s->max_before, fabs(before));
    s->max_after = fmax(s->max_after, fabs(after));

    if (fabs(after) < fabs(before))
        s->improved++;
    if (fabs(after) <= 1.0)
        s->within_one++;
}

static int measure_case(hantek_device_t *device,
                        const hantek_config_t *base,
                        const validation_case_t *c,
                        summary_t *all, summary_t *mode_summary)
{
    hantek_config_t cfg = make_config(base, c);
    int rc = hantek_configure(device, &cfg);
    if (rc != HANTEK_OK)
        return rc;

    bool sensitive = c->mode_index == 1 && c->vdiv == HANTEK_VDIV_2MV;
    unsigned settling = sensitive ? 5u : 1u;
    unsigned repeats = sensitive ? 20u : 5u;
    samples_t samples[HANTEK_MAX_CHANNELS] = {0};
    hantek_frame_t frame;

    for (unsigned r = 0; r < settling + repeats; r++) {
        rc = hantek_capture(device, waveform, sizeof(waveform),
                            CAPTURE_TIMEOUT_MS, &frame);
        if (rc != HANTEK_OK)
            return rc;

        if (frame.channel_mask != c->mask || frame.sample_count == 0)
            return HANTEK_ERR_PROTOCOL;

        if (r < settling)
            continue;

        for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {
            if (!cfg.channels[ch].enabled)
                continue;

            const hantek_scaling_t *s = &frame.scaling[ch];
            const hantek_scaling_t *expected = &c->corrected[ch];

            if (!scaling_valid(s) ||
                fabs(s->zero_code - expected->zero_code) > SCALING_TOLERANCE ||
                !gain_equal(s->volts_per_count, expected->volts_per_count))
                return HANTEK_ERR_BAD_CALIBRATION;

            for (uint32_t i = 0; i < frame.sample_count; i++) {
                uint8_t code;
                rc = hantek_frame_get_sample(&frame, ch, i, &code);
                if (rc != HANTEK_OK)
                    return rc;
                add_sample(&samples[ch], code);
            }
        }
    }

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {
        if (!cfg.channels[ch].enabled)
            continue;

        const samples_t *s = &samples[ch];
        if (s->count == 0)
            return HANTEK_ERR_PROTOCOL;

        double mean = (double)s->sum / s->count;
        double variance = (double)s->sum_sq / s->count - mean * mean;
        double noise = sqrt(fmax(0.0, variance));
        double before = mean - c->reference[ch].zero_code;
        double after = mean - c->corrected[ch].zero_code;
        double gain = c->corrected[ch].volts_per_count;
        double correction = coefficients[ch][c->vdiv][c->mode_index][c->bw]
                                .correction;
        bool saturated = s->min == 0 || s->max == 255;

        printf("%u,%u,%s,%u,0x%02X,%" PRIu64 ",%u,%u,"
               "%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,"
               "%.9f,%.9f,%.9f,%.9g,%u\n",
               ch + 1, (unsigned)modes[c->mode_index],
               vdiv_names[c->vdiv], c->bw, (unsigned)c->mask,
               s->count, (unsigned)s->min, (unsigned)s->max,
               mean, c->reference[ch].zero_code, c->corrected[ch].zero_code,
               correction, before, after, before * gain * 1000.0,
               after * gain * 1000.0, noise, gain, (unsigned)saturated);

        add_comparison(all, before, after, saturated);
        add_comparison(mode_summary, before, after, saturated);
    }

    return ferror(stdout) ? HANTEK_ERR_FILE_IO : HANTEK_OK;
}

static void print_summary(const char *label, const summary_t *s)
{
    fprintf(stderr, "\n%s\n"
                    "Valid comparisons: %u\n"
                    "Saturated comparisons: %u\n",
            label, s->count, s->saturated);

    if (s->count == 0)
        return;

    fprintf(stderr, "RMS error before: %.6f counts\n"
                    "RMS error after:  %.6f counts\n"
                    "Maximum error before: %.6f counts\n"
                    "Maximum error after:  %.6f counts\n"
                    "Improved comparisons: %u / %u\n"
                    "Within one ADC count: %u / %u\n",
            sqrt(s->sum_before_sq / s->count),
            sqrt(s->sum_after_sq / s->count),
            s->max_before, s->max_after,
            s->improved, s->count, s->within_one, s->count);
}

int main(int argc, char **argv)
{
    if (argc != 2 && argc != 3) {
        fprintf(stderr, "Usage: %s [offset.csv] runtime_full.csv\n",
                argv[0]);
        return EXIT_FAILURE;
    }

    /* Keep the CSV decimal separator independent of desktop locale. */
    setlocale(LC_NUMERIC, "C");

    const char *runtime = argv[argc - 1];
    hantek_device_t *device = NULL;
    const char *operation = "Creating device";
    int rc = hantek_create(&device);
    int status = EXIT_FAILURE;

    if (rc != HANTEK_OK)
        goto done;

    operation = "Opening device";
    rc = hantek_open(device);
    if (rc != HANTEK_OK)
        goto done;

    hantek_device_info_t info;
    operation = "Reading device information";
    rc = hantek_get_info(device, &info);
    if (rc != HANTEK_OK)
        goto done;

    fprintf(stderr, "Device: %s\nSerial: %s\n", info.name, info.serial);

    if (argc == 3) {
        operation = "Loading static calibration";
        rc = hantek_load_offset_calibration(device, argv[1]);
        if (rc != HANTEK_OK)
            goto done;
        fprintf(stderr, "Static calibration: %s\n", argv[1]);
    } else {
        fprintf(stderr, "Using reference scaling coefficients.\n");
    }

    hantek_config_t base;
    operation = "Initializing configuration";
    rc = hantek_config_default(&base);
    if (rc != HANTEK_OK)
        goto done;

    operation = "Collecting uncorrected reference scaling";
    rc = collect_reference(device, &base);
    if (rc != HANTEK_OK)
        goto done;

    operation = "Loading runtime calibration";
    rc = hantek_zero_load(device, runtime);
    if (rc != HANTEK_OK)
        goto done;

    operation = "Checking full v3 calibration table";
    rc = read_expected(runtime);
    if (rc != HANTEK_OK)
        goto done;

    int64_t timestamp;
    operation = "Reading calibration timestamp";
    rc = hantek_zero_get_timestamp(device, &timestamp);
    if (rc != HANTEK_OK)
        goto done;

    fprintf(stderr, "Calibration timestamp: %" PRId64 "\n"
                    "Loaded coefficients: %u / %u\n",
            timestamp, (unsigned)KEY_COUNT, (unsigned)KEY_COUNT);

    operation = "Verifying effective scaling";
    rc = verify_scaling(device, &base);
    if (rc != HANTEK_OK)
        goto done;

    fprintf(stderr, "\nWarm up the oscilloscope for 15-20 minutes.\n"
                    "Disconnect all external signals.\n"
                    "Ground all four inputs.\n"
                    "Press ENTER to start independent validation.\n");

    if (getchar() == EOF) {
        fprintf(stderr, "Validation cancelled.\n");
        goto done;
    }

    puts("channel,mode,vdiv,bw_limit,mask,samples,min,max,mean,"
         "zero_before,zero_after,correction,error_before,error_after,"
         "mv_before,mv_after,noise,volts_per_count,saturated");

    summary_t all = {0};
    summary_t by_mode[HANTEK_ADC_MODE_COUNT] = {0};

    operation = "Validating acquisition";
    for (unsigned i = 0; i < CONFIG_COUNT; i++) {
        validation_case_t *c = &cases[i];
        fprintf(stderr, "[%u/%u] mode=%u %s BW=%s mask=0x%02X\n",
                i + 1, CONFIG_COUNT, (unsigned)modes[c->mode_index],
                vdiv_names[c->vdiv], c->bw ? "ON" : "OFF",
                (unsigned)c->mask);

        rc = measure_case(device, &base, c, &all,
                          &by_mode[c->mode_index]);
        if (rc != HANTEK_OK)
            goto done;
    }

    operation = "Writing CSV report";
    if (fflush(stdout) != 0 || ferror(stdout)) {
        rc = HANTEK_ERR_FILE_IO;
        goto done;
    }

    for (unsigned m = 0; m < HANTEK_ADC_MODE_COUNT; m++) {
        char label[32];
        snprintf(label, sizeof(label), "ADC mode %u", (unsigned)modes[m]);
        print_summary(label, &by_mode[m]);
    }

    print_summary("Full validation summary (mask-weighted)", &all);
    fprintf(stderr, "Completed configurations: %u / %u\n",
            CONFIG_COUNT, CONFIG_COUNT);
    fprintf(stderr, "Scaling verification: PASS\n");

    if (all.count != COMPARISON_COUNT || all.saturated != 0) {
        fprintf(stderr, "Measurement coverage: FAIL\n");
        goto done;
    }

    fprintf(stderr, "Measurement coverage: PASS\n");
    /* No arbitrary accuracy threshold: the CSV is experimental evidence. */
    status = EXIT_SUCCESS;

done:
    if (rc != HANTEK_OK)
        fprintf(stderr, "%s failed: %d\n", operation, rc);
    hantek_destroy(device);
    return status;
}
