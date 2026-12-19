# libhantek Public API

**Target version:** 0.1.0  
**Language:** C11  
**Verified device:** Hantek 6254BE on Linux

## 1. Overview

Applications include `hantek.h` and link against the library. The public interface does not expose libusb handles or protocol commands. Device state is encapsulated in an opaque `hantek_device_t` context. Operations are synchronous; callers must serialize access to a context.

This reference describes the implemented interface, not a proposed streaming API. Channel indices are zero-based (0 through 3), whereas printed channel names and calibration CSV channel numbers are one-based.

## 2. Building and linking

From the project root:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

For a CMake application in the same project, link the `hantek` target:

```cmake
add_executable(my_scope my_scope.c)
target_link_libraries(my_scope PRIVATE hantek)
```

For a standalone Linux application using the static archive:

```sh
cc -std=c11 -Wall -Wextra -Iinclude my_scope.c \
    build/libhantek.a $(pkg-config --libs libusb-1.0) -lm \
    -o my_scope
```

USB permissions must permit access to VID 04b5, PID 6cde. A suitable udev rule can grant access without running the application as root.

## 3. Device lifecycle

```c
int hantek_create(hantek_device_t **device);
void hantek_destroy(hantek_device_t *device);
int hantek_open(hantek_device_t *device);
void hantek_close(hantek_device_t *device);
int hantek_get_info(const hantek_device_t *device,
                    hantek_device_info_t *info);
```

| Function | Contract |
|---|---|
| `create` | Allocate a device context; return it through the output pointer on success. |
| `open` | Open the first matching USB device, initialize hardware and read factory calibration. Requires CLOSED. |
| `close` | Release USB resources, clear session calibration and return to CLOSED. Context remains reusable. |
| `destroy` | Close and free the context. Do not use the pointer afterwards. |
| `get_info` | Copy cached device identification; available even in ERROR, but not CLOSED. |

Repeated open without close is rejected. Close and destroy return no status; cleanup is best effort. Device selection by serial is not currently exposed.

### State model

```text
CLOSED --open--> OPEN --configure--> CONFIGURED
                   |                    |
                   +--hardware error----+--> ERROR

OPEN / CONFIGURED / ERROR --close--> CLOSED
```

A failed open leaves the context CLOSED. Invalid configuration parameters do not invalidate an existing configuration. A failure after hardware configuration begins can leave the device in ERROR. A recoverable readiness timeout with successful STOP leaves it CONFIGURED.

## 4. Configuration

```c
int hantek_config_default(hantek_config_t *config);
int hantek_configure(hantek_device_t *device,
                     const hantek_config_t *config);
int hantek_get_config(const hantek_device_t *device,
                      hantek_config_t *config);
```

Initialize with `hantek_config_default`, modify fields, then call `hantek_configure`. The library copies the configuration on success. `get_config` returns a copy of the last committed configuration and requires CONFIGURED.

| Field | Meaning / constraints |
|---|---|
| `channels[0..3].enabled` | At least one channel must be enabled. |
| `channels[].vdiv` | One of the 12 `HANTEK_VDIV_*` values. |
| `channels[].coupling` | `HANTEK_COUPLING_DC` or `HANTEK_COUPLING_AC`. |
| `channels[].bandwidth_limit` | Enable bandwidth limiting. |
| `channels[].position` | Vertical position code, 0..255; 128 is nominal center. |
| `timebase` | Index 0..35, in a 1-2-5 sequence starting at 2 ns/div. |
| `buffer_len` | Must equal `HANTEK_BUFFER_LEN` (4096). |
| `trigger.source` | Enabled channel index, 0..3. |
| `trigger.level` | Raw trigger code, 0..228; not volts. |
| `trigger.sweep` | `HANTEK_TRIGGER_AUTO` or `HANTEK_TRIGGER_NORMAL`. |
| `trigger.slope` | `HANTEK_TRIGGER_RISING` or `HANTEK_TRIGGER_FALLING`. |
| `trigger.horizontal_position_percent` | Finite value in 0..100. |

Ranges in enum order: 2 mV, 5 mV, 10 mV, 20 mV, 50 mV, 100 mV, 200 mV, 500 mV, 1 V, 2 V, 5 V, 10 V per division.

Default configuration: CH1 enabled, 1 V/div, DC, position 128, bandwidth limit disabled, timebase 15 (200 us/div), auto rising trigger on CH1, level 128, horizontal position 50%, buffer length 4096.

ADC mode depends on enabled channel count and timebase; it is not simply the number of enabled channels. See `protocol.md` for details.

## 5. Waveform acquisition

```c
int hantek_capture(hantek_device_t *device,
                   uint8_t *buffer, size_t capacity,
                   uint32_t timeout_ms, hantek_frame_t *frame);
int hantek_frame_get_sample(const hantek_frame_t *frame,
                            unsigned channel, uint32_t index,
                            uint8_t *sample);
int hantek_frame_get_voltage(const hantek_frame_t *frame,
                             unsigned channel, uint32_t index,
                             double *voltage);
```

Capture requires CONFIGURED, a writable caller-owned buffer, a frame output pointer and a nonzero timeout. `HANTEK_MAX_FRAME_BYTES` (16384) is sufficient for any supported channel configuration. The timeout governs readiness polling; it is not a strict deadline for the entire operation, because USB transfers have their own timeouts.

The frame borrows the buffer. Do not free or overwrite the buffer while reading that frame. A subsequent capture into the same buffer invalidates its previous waveform contents. Scaling is copied into the frame, so later configuration or calibration changes do not alter its stored scaling.

| Frame field | Meaning |
|---|---|
| `data`, `data_len` | Raw buffer pointer and byte length. |
| `channel_mask` | Enabled channels as a bit mask. |
| `stride` | Raw bytes per sample group: 1, 2 or 4. |
| `sample_count` | Number of usable samples per enabled channel. |
| `skip_samples` | Leading sample groups excluded by accessors. |
| `sample_interval_ns` | Nominal sample interval in nanoseconds. |
| `triggered` | Hardware trigger indication. |
| `trigger_sample` | Nominal trigger sample index; not independently validated at high speed. |
| `state` | Raw device state word. |
| `trigger_address`, `end_address`, `start_address` | Raw acquisition RAM addressing diagnostics. |
| `scaling[4]` | Per-channel zero code and volts per count. |

Triggered captures normally return 4096 usable samples; untriggered captures discard 16 leading groups and return 4080. Raw data length includes discarded groups. For three enabled channels the stride is four. Use accessors rather than assuming a packed layout.

Accessors require a valid enabled channel and an index less than `sample_count`. Voltage conversion is:

```text
voltage = (ADC code - zero_code) * volts_per_count
```

Voltage is at the oscilloscope input. Apply external probe attenuation in the application. The library does not automatically detect a probe's physical switch setting.

## 6. Minimal capture example

```c
#include <stdio.h>
#include <stdint.h>
#include "hantek.h"

int main(void)
{
    hantek_device_t *device = NULL;
    hantek_config_t cfg;
    hantek_frame_t frame;
    static uint8_t buffer[HANTEK_MAX_FRAME_BYTES];
    int rc;

    rc = hantek_create(&device);
    if (rc != HANTEK_OK) goto done;
    rc = hantek_open(device);
    if (rc != HANTEK_OK) goto done;
    rc = hantek_config_default(&cfg);
    if (rc != HANTEK_OK) goto done;

    cfg.channels[0].vdiv = HANTEK_VDIV_100MV;
    cfg.trigger.level = 153;
    rc = hantek_configure(device, &cfg);
    if (rc != HANTEK_OK) goto done;

    rc = hantek_capture(device, buffer, sizeof buffer,
                        2000, &frame);
    if (rc != HANTEK_OK) goto done;

    puts("time_ns,ch1_volts");
    for (uint32_t i = 0; i < frame.sample_count; ++i) {
        double voltage;
        rc = hantek_frame_get_voltage(&frame, 0, i, &voltage);
        if (rc != HANTEK_OK) goto done;
        printf("%.3f,%.9f\n", i * frame.sample_interval_ns,
               voltage);
    }

done:
    if (rc != HANTEK_OK)
        fprintf(stderr, "%s (%d)\n", hantek_strerror(rc), rc);
    if (device != NULL) hantek_destroy(device);
    return rc == HANTEK_OK ? 0 : 1;
}
```

This example uses the default host scaling and does not load optional calibration files. The time axis starts at the first usable sample, not the trigger point.

## 7. Static offset calibration

```c
int hantek_load_offset_calibration(hantek_device_t *device,
                                   const char *filename);
```

Requires OPEN or CONFIGURED. Loads the host-side offset coefficient CSV with 144 entries (four channels, twelve ranges, three ADC modes). A successful load clears existing runtime zero corrections, because their baseline may have changed. A failed load leaves the previous calibration intact.

The static offset file does not itself enforce device serial identity; applications must select the correct device-specific file. Load static calibration before runtime calibration. Offset models are applied only within their measured position interval; otherwise reference scaling is used.

## 8. Runtime zero calibration

```c
int hantek_zero_calibrate(hantek_device_t *device,
                          unsigned channel, uint8_t *buffer,
                          size_t capacity, uint32_t timeout_ms);
int hantek_zero_clear(hantek_device_t *device, unsigned channel);
int hantek_zero_get(const hantek_device_t *device,
                    unsigned channel, double *correction);
int hantek_zero_calibrate_all(hantek_device_t *device,
                              uint8_t *buffer, size_t capacity,
                              uint32_t timeout_ms,
                              hantek_zero_report_t *report);
```

Disconnect external signals and ground the relevant inputs before calibration. The library cannot verify that an input is physically grounded.

Single-channel calibration requires CONFIGURED, an enabled channel, DC coupling, position 128, bandwidth limiting disabled and AUTO sweep. It measures the offset relative to the static baseline without applying an existing runtime correction. Saturated measurements are rejected. Successful calibration replaces the entry for the current channel, range and ADC mode.

`zero_get` returns the correction in ADC counts for the active channel/range/mode; it requires enabled channel, DC, position 128 and full bandwidth. Missing corrections return INVALID_STATE. `zero_clear` clears the entry for the selected channel and current range/mode, not the entire table.

All-range calibration requires CONFIGURED and a full 16384-byte buffer. It temporarily configures four channels, mode 4, DC, position 128, full bandwidth and timebase 15. For each of 12 ranges it discards one settling capture and measures five captures. It restores the original configuration and commits all 48 coefficients only if measurement and restoration both succeed. Existing entries for modes 1 and 2 are preserved. The timeout is per acquisition, not for the entire sweep.

The report contains `results[channel][range]`, `mode`, `completed_ranges`, `calibration_status`, `restore_status` and `committed`. Each result contains sample/frame counts, mean, standard deviation, min/max, frame-mean standard deviation, static zero, correction, saturation and validity flags. Valid individual measurements do not imply a committed transaction. Check the return code and `committed` before using the report as evidence of success. Early validation failures may leave report fields unpopulated.

Runtime corrections apply only to matching channel/range/mode at DC, position 128 and full bandwidth. Mode 4 calibration also applies to single-channel acquisitions operating in mode 4. Corrections adjust zero code, not gain.

## 9. Persistence

```c
int hantek_zero_save(const hantek_device_t *device,
                     const char *filename);
int hantek_zero_load(hantek_device_t *device,
                     const char *filename);
int hantek_zero_get_timestamp(const hantek_device_t *device,
                              int64_t *timestamp);
```

All three require OPEN or CONFIGURED. Save requires at least one valid correction and a positive timestamp. Load validates CSV version, device serial and static baseline fingerprint; it replaces the runtime table only after successful validation. Version 1 runtime files are not supported by the current version 2 loader.

The timestamp is Unix epoch seconds, conservatively representing the oldest retained calibration time. It is not a guarantee of current calibration accuracy. Save uses a temporary file and rename; full crash durability of the parent directory is not guaranteed.

Recommended startup sequence:

```text
create -> open -> load static offset -> load runtime zero
       -> configure -> capture
```

If runtime loading fails, report the error and explicitly choose whether to proceed with static/reference scaling or perform a new grounded calibration. Do not silently treat a mismatched file as valid. Closing the device clears session calibration; reload files after reopening. No calibration API writes factory EEPROM.

## 10. Return values and recovery

```c
const char *hantek_strerror(int error);
```

Integer-returning public operations use `HANTEK_OK` (0) for success and negative error codes for failure. Native libusb errors may propagate unchanged. The returned error string is library-owned; do not modify or free it.

| Error suffix (prefix HANTEK_ERR_) | Value | Meaning |
|---|---:|---|
| NOT_FOUND | -1000 | Device not found |
| INVALID_PARAMETER | -1001 | Invalid argument |
| PROTOCOL | -1002 | Invalid protocol response |
| TIMEOUT | -1003 | Acquisition readiness timeout or propagated timeout |
| OVERRUN | -1004 | Overrun |
| BAD_CALIBRATION | -1005 | Invalid calibration measurement/data |
| SHORT_WRITE | -1006 | Incomplete transfer |
| BUFFER_TOO_SMALL | -1007 | Insufficient buffer |
| INVALID_STATE | -1008 | Operation unavailable in current state |
| NO_MEMORY | -1009 | Allocation failed |
| FILE_IO | -1010 | File or related system operation failed |
| FILE_FORMAT | -1011 | Invalid file format |
| INCOMPLETE_CALIBRATION | -1012 | Required calibration entries missing |
| SERIAL_MISMATCH | -1013 | Runtime file belongs to another device |
| UNSUPPORTED_VERSION | -1014 | Unsupported file version |
| BASELINE_MISMATCH | -1015 | Runtime file baseline differs |

A readiness timeout with successful STOP permits another capture. A transport failure, failed STOP or partial hardware configuration can require explicit recovery. Do not assume every timeout is recoverable. The public API does not expose the internal state query; applications can conservatively recover after uncertain hardware errors:

```text
close -> open -> reload calibration -> configure -> capture
```

Do not automatically retry a failed calibration transaction without checking the error and physical setup. Cached device information can still be queried in ERROR. See `error_handling.md` for the planned detailed recovery reference.

## 11. Ownership and limitations

- Device context is library allocated and released by destroy.
- Configuration, information, frame and report structures are caller owned.
- Waveform storage is caller owned and must outlive its use by frame accessors.
- No explicit allocation is required in the normal waveform acquisition path; USB and file libraries may allocate internally.
- Serialize operations on each context. No background worker or streaming interface is provided.
- Absolute gain calibration, independently verified high-speed sampling frequency and precise high-speed trigger positioning are outside the verified scope.
- Hardware regression on the 6254BE passed initialization, capture, runtime zero calibration and persistence. Other models are not established as compatible.

## 12. Related documents

- [Architecture](architecture.md)
- [Protocol](protocol.md)
- [Calibration](calibration.md) (planned)
- [Error handling](error_handling.md) (planned)
- [Testing](testing.md) (planned)

This reference was prepared from the development history and the available `hantek.c` snapshot. The latest public headers and complete source tree were not available for a fresh signature audit; the example has not been compiled against the final checkout. Verify declarations against `include/hantek.h` before release.
