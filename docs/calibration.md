# Calibration

libhantek - v0.1.0 documentation

## 1. Purpose and scope

The calibration subsystem converts raw ADC codes into input voltages and reduces
zero-line displacement when switching vertical ranges. It separates factory
hardware calibration, host-side static offset models, and runtime zero correction.
Absolute gain calibration is not yet experimentally established across all ranges.
The library does not write calibration data to the oscilloscope EEPROM.

## 2. Voltage conversion

For each enabled channel, the frame contains a snapshot of its scaling parameters:

```
voltage = (adc_code - zero_code) * volts_per_count
```

ADC codes are unsigned 8-bit values. Voltage is expressed in volts at the input
connector; external probe attenuation is the application's responsibility.

The reference gain model is:

```
volts_per_count = volts_per_division / counts_per_division
```

| ADC mode | Reference counts/div |
|---|---:|
| 1 | 21.1 |
| 2 | 21.6 |
| 4 | 24.15 |

These reference constants were inherited from the reference implementation, not
independently calibrated for every range of the tested 6254BE. The vertical
calibration table supports a gain override, but the offset characterization and
runtime zero procedures do not measure gain.

ADC mode is the internal hardware sampling configuration, not necessarily the
number of enabled channels. For example, one enabled channel at timebase index
15 uses mode 4.

## 3. Factory calibration

The device initialization sequence reads factory calibration through vendor
request 0xA2. The primary calibration area at 0x1600 contains 577 little-endian
16-bit words, including the validity marker 0xFBCF. The amplitude calibration
area at 0x1B00 contains 288 coefficients and a marker 0xFACF. The unity amplitude
coefficient is 0x0400.

The primary calibration is used to calculate hardware vertical position words.
The amplitude coefficients are used when configuring hardware amplitude trims.
The implementation can fall back to unity amplitude coefficients when amplitude
calibration is unavailable or invalid. These hardware adjustments are distinct
from the software conversion of acquired samples to volts.

Relevant modules: `calibration.c`, `hardware.c`, `protocol.c`.

## 4. Reference zero model

Before host-side calibration, the software estimates the ADC zero code by linear
interpolation between reference endpoints:

```
zero_ref(p) = lo + (hi - lo) * p / 255
```

Here p is the vertical position, an integer from 0 to 255.

| Mode | Normal lo | Normal hi | Narrow lo | Narrow hi |
|---|---:|---:|---:|---:|
| 1 | 43 | 212 | 99 | 156 |
| 2 | 39 | 216 | 92 | 162 |
| 4 | 31 | 224 | 89 | 166 |

The narrow reference endpoints apply to the 50 mV/div, 500 mV/div and 5 V/div
ranges. These are empirical reference parameters, not manufacturer specifications.

## 5. Static offset characterization

The static model is indexed by physical channel, vertical range and ADC mode.
There are 4 * 12 * 3 = 144 possible entries.

The characterization utility `examples/characterize_offset.c` measures grounded
inputs at positions 0, 64, 128, 192 and 255. It selects one channel at a time and
uses timebase indices 6, 7 and 15 to exercise modes 1, 2 and 4 respectively.
Each configuration uses DC coupling, one settling acquisition and five recorded
acquisitions. The complete experiment comprises 720 configurations and 3600
recorded frames, plus 720 settling frames.

```
./build/characterize_offset > offset.csv
python3 tools/analyze_offset.py offset.csv offset_coefficients.csv > offset_report.txt
```

Ground the inputs before running this procedure. Allow the instrument to reach
stable operating conditions. The exact warm-up duration has not been established.

The analysis excludes measurements reaching ADC code 0 or 255, averages the
remaining repeated means at each position, and fits a straight line using at
least three usable positions:

```
zero_static(p) = zero_intercept + zero_slope * p
```

The fit is ordinary least squares with equal weighting of the retained position
means. It is not an independent validation of the model. Residuals are expressed
in ADC counts.

The reported characterization produced 144 models, with mean per-model RMS
residual 0.170752 counts, worst per-model RMS 1.064982 counts and maximum absolute
fit residual 1.593141 counts.

## 6. Static calibration file

The CSV header is:

```csv
channel,mode,vdiv,zero_intercept,zero_slope,position_min,position_max,rms_error,max_residual
```

Channels in files are numbered 1 through 4; C API channel indices are zero-based.
Mode is 1, 2 or 4. Vertical range labels are 2mV, 5mV, 10mV, 20mV, 50mV,
100mV, 200mV, 500mV, 1V, 2V, 5V and 10V.

The loader requires a complete set of 144 unique entries and validates the
coefficients and position intervals before committing the table. Loading a new
static offset table clears runtime corrections because their baseline may change.
The fitted model is used only within its measured position interval; outside that
interval the reference zero model is used instead of extrapolating the fit.

The static CSV does not contain a device serial number. Keep it associated with
the instrument on which it was measured. The runtime file's serial and baseline
checks do not independently establish the origin of a static CSV.

Public entry point:

```c
int hantek_load_offset_calibration(hantek_device_t *device,
                                   const char *filename);
```

Relevant modules: `vertical_calibration.c`, `calibration_csv.c`, `scaling.c`.

## 7. Runtime zero correction

Static calibration describes the average position-dependent zero response.
Runtime correction compensates the residual offset measured with grounded inputs
under current operating conditions.

```
correction = measured_mean - static_zero
zero_effective = static_zero + correction
voltage = (adc_code - zero_effective) * volts_per_count
```

A positive correction increases the effective zero code. This reduces the
reported voltage for a fixed ADC code. Corrections are stored in ADC counts,
not volts, and indexed by channel, range and mode. The measured baseline excludes
any previous runtime correction, so repeated calibration replaces a correction
rather than accumulating it.

A correction measured at position 128 is applied as an additive offset at other
positions. This assumes that the short-term offset change is approximately
independent of position; it is not a new slope calibration.

### 7.1 Individual calibration

```c
int hantek_zero_calibrate(hantek_device_t *device, unsigned channel,
                         uint8_t *buffer, size_t capacity,
                         uint32_t timeout_ms);
int hantek_zero_get(const hantek_device_t *device, unsigned channel,
                    double *correction);
int hantek_zero_clear(hantek_device_t *device, unsigned channel);
```

Individual calibration operates on the active configuration. Ground the channel
being measured. The get and clear functions address the active range and mode.

### 7.2 All-range quick calibration

```c
int hantek_zero_calibrate_all(hantek_device_t *device,
                             uint8_t *buffer, size_t capacity,
                             uint32_t timeout_ms,
                             hantek_zero_report_t *report);
```

The device must be configured. The caller supplies a waveform buffer of at least
HANTEK_MAX_FRAME_BYTES (16384 bytes) and a report structure. The timeout applies
to individual acquisition readiness waits, not to the entire calibration sweep.

The procedure saves the original configuration and temporarily selects:

- All four channels, ADC mode 4, timebase index 15 (200 us/div).
- DC coupling, full bandwidth, vertical position 128.
- Automatic rising-edge trigger, source CH1, level 128, horizontal position 50%.
- Each of the 12 vertical ranges in turn.

For each range, one settling frame is discarded and five measurement frames are
processed. This requires 72 acquisitions, of which 60 contribute statistics.
All four inputs must be grounded. The result is 48 corrections for mode 4;
existing mode 1 and mode 2 entries are preserved, not recalibrated.

## 8. Measurement statistics and validity

The statistics module uses Welford's online algorithm for the mean and population
variance, avoiding storage of a second full waveform. Each channel accumulates
sample statistics and separate statistics of frame means.

The report contains sample count, frame count, mean, population standard
deviation, minimum, maximum, frame-mean standard deviation, static zero,
correction, saturation and validity. A sample reaching 0 or 255 marks saturation
and invalidates that channel's zero measurement. A valid result does not by itself
prove the input was grounded: a nonzero external signal can bias the mean without
clipping. Grounding remains an operator requirement.

Untriggered frames omit the first 16 potentially stale samples, so the total
processed sample count can vary between otherwise identical sweeps.

Relevant modules: `statistics.c`, `zero_measurement.c`, `zero_correction.c`.

## 9. Transaction and recovery semantics

The all-range operation builds a pending correction table. It commits the table
only after all measurements succeed and the original configuration is restored.

| Outcome | Commit | Final state |
|---|---|---|
| Successful sweep and restore | Yes | CONFIGURED |
| Saturation, successful restore | No | CONFIGURED |
| Readiness timeout, successful STOP and restore | No | CONFIGURED |
| Unrecoverable communication failure | No | ERROR |
| Configuration restoration failure | No | ERROR |

The report separates calibration_status, restore_status, completed_ranges and
committed. Individual valid results in an unsuccessful report are diagnostics,
not evidence that the correction table was committed. Recoverable failures leave
previously committed corrections and their timestamp unchanged. In ERROR state,
close and reopen the device, reload calibration files and configure it again.
Closing the device clears in-memory calibration state.

All five scenarios have passed mock-based transaction tests, including explicit
recovery after communication failure. Actual USB disconnect fault injection was
not part of the final hardware regression.

## 10. Runtime persistence

```c
int hantek_zero_save(const hantek_device_t *device, const char *filename);
int hantek_zero_load(hantek_device_t *device, const char *filename);
int hantek_zero_get_timestamp(const hantek_device_t *device,
                              int64_t *timestamp);
```

The runtime CSV version 2 contains metadata followed by correction records.
Illustrative format (the fingerprint and correction below are examples):

```csv
HANTEK_RUNTIME_ZERO,2
serial,64C23442
timestamp,1797697745
baseline,123456789abcdef0
channel,mode,vdiv,correction
1,4,2mV,3.882152
```

The timestamp is Unix time in seconds. When corrections from different calibration
sessions coexist, the library conservatively retains the oldest timestamp. It
is not a per-entry timestamp and does not establish a guaranteed validity period.

The baseline fingerprint uses FNV-1a 64-bit hashing of the effective static zero
values at position 128 for all channels, ranges and modes, with a versioned,
deterministic byte representation. Gain is excluded because corrections are in
ADC counts. The fingerprint detects incompatible zero baselines; it is not a
cryptographic signature and does not authenticate the file or cover every
position-dependent model property.

The loader checks format version, serial, baseline, valid indices, finite
corrections and duplicate entries before committing. Version 1 is rejected.
A failed load leaves the existing table unchanged. Partial tables are supported.

Saving uses a temporary file, flush, fsync, close and rename. This protects against
ordinary partial-file replacement; parent directory fsync is not implemented,
so full power-loss durability is not guaranteed. CSV processing assumes a
compatible numeric locale (decimal point).

Relevant modules: `zero_csv.c`, `calibration_fingerprint.c`.

## 11. Recommended operating workflow

1. Open the instrument and load its static offset CSV, if available.
2. Load a compatible runtime zero CSV if its calibration remains appropriate.
3. Configure the desired acquisition settings.
4. When zero drift becomes noticeable, disconnect signals and ground all inputs.
5. Run quick zero calibration, check the report and save the committed result.
6. Reconnect signals and resume acquisition.

Example command-line workflow:

```sh
./build/quick_zero offset_coefficients.csv runtime_zero.csv > quick_zero_report.csv
./build/validate_zero_persistence offset_coefficients.csv runtime_zero.csv > persistence_report.csv
```

The second command requires grounded inputs as well. The static characterization
need not be repeated for every session. Runtime correction can be repeated when
operating conditions change; no fixed recalibration interval has been verified.

## 12. Hardware validation

Tested instrument: Hantek 6254BE, device name 6000, PCB V1.00, serial 64C23442.

### 12.1 Quick zero regression

| Parameter | Result |
|---|---:|
| ADC mode | 4 |
| Completed ranges | 12/12 |
| Valid coefficients | 48/48 |
| Saturated channels | 0 |
| Processed samples | 979200 |
| Calibration status | 0 |
| Restore status | 0 |
| Committed | yes |
| Execution time | 5.406 s |
| Configuration restoration | PASS |
| Active CH1 correction | -1.438213 counts |

### 12.2 Persistence regression

| Parameter | Result |
|---|---:|
| Loaded corrections | 48/48 |
| Valid comparisons | 48 |
| Saturated comparisons | 0 |
| Maximum scaling discrepancy | 0 counts |
| RMS error before | 3.795049 counts |
| RMS error after | 0.580549 counts |
| Maximum error before | 15.369479 counts |
| Maximum error after | 2.302598 counts |
| Improved entries | 40/48 |
| Within one ADC count | 45/48 |
| Persistence verification | PASS |

RMS zero offset decreased by approximately 84.7%, or a factor of 6.54.
The zero scaling discrepancy verifies consistent application of saved corrections;
it does not imply zero physical measurement error. The residual may reflect noise,
thermal drift or analog repeatability. These causes were not isolated in this test.

### 12.3 Gain sanity check

With the calibration output connected through a nominal x10 probe at 100 mV/div,
the final regression measured ADC codes 125 through 178, or 53 counts peak to peak.
The reported input amplitude was 0.2195 Vpp (2.1946 Vpp after probe correction).
An earlier independent oscilloscope measurement was approximately 2.12 Vpp at
999 Hz. The amplitude difference is about 3.5%; this is a sanity check, not a
traceable gain calibration or an accuracy specification.

## 13. Limitations and future work

- Quick zero calibrates mode 4 only; modes 1 and 2 need separate measurements.
- Static offset files are not intrinsically serial-bound.
- Runtime correction is additive and does not compensate gain or nonlinearities.
- Coupling, bandwidth and temperature are not independent calibration table axes.
- Saturation detection cannot establish that the input is grounded.
- No guaranteed thermal stability or calibration validity interval is specified.
- Absolute gain calibration requires a suitable known voltage reference.
- Trigger positioning and actual high-speed sampling frequency require separate
  verification; neither is corrected by this subsystem.

## 14. Implementation reference

| Module | Responsibility |
|---|---|
| calibration.c | Factory calibration and hardware trim calculations |
| vertical_calibration.c | Host-side static model table |
| calibration_csv.c | Static offset CSV loader |
| scaling.c | ADC-to-voltage scaling |
| statistics.c | Online statistics |
| zero_measurement.c | Grounded frame measurement and correction calculation |
| zero_correction.c | Runtime correction table |
| zero_csv.c | Runtime persistence |
| calibration_fingerprint.c | Static baseline compatibility fingerprint |
| hantek.c | Public API, transaction orchestration and lifecycle |

This document records the implemented design and reported regression results from
project development. It is not a fresh audit of the latest source checkout or a
manufacturer calibration specification.
