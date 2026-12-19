# Error handling and recovery

Project: libhantek  
Target release: v0.1.0

## 1. Design principles

The library uses synchronous operations and explicit error propagation. Public functions returning an integer status return `HANTEK_OK` (0) on success or a negative error code on failure. Native libusb errors may be propagated unchanged. Internal transport read operations instead return a byte count on success.

The library does not automatically reconnect, retry failed hardware configuration, or run background recovery threads. The application owns the recovery policy.

A rejected argument is different from a failed hardware operation: the former should leave a valid device state unchanged, whereas the latter may leave the hardware configuration uncertain.

## 2. Error codes

The public definitions are in `include/hantek_error.h`.

| Symbol | Value | Meaning |
|---|---:|---|
| `HANTEK_OK` | 0 | Success |
| `HANTEK_ERR_NOT_FOUND` | -1000 | Device not found |
| `HANTEK_ERR_INVALID_PARAMETER` | -1001 | Invalid argument or configuration |
| `HANTEK_ERR_PROTOCOL` | -1002 | Invalid or unexpected protocol response |
| `HANTEK_ERR_TIMEOUT` | -1003 | Operation timed out |
| `HANTEK_ERR_OVERRUN` | -1004 | Overrun condition |
| `HANTEK_ERR_BAD_CALIBRATION` | -1005 | Invalid calibration data or measurement |
| `HANTEK_ERR_SHORT_WRITE` | -1006 | Incomplete transport write |
| `HANTEK_ERR_BUFFER_TOO_SMALL` | -1007 | Insufficient buffer capacity |
| `HANTEK_ERR_INVALID_STATE` | -1008 | Operation not permitted in current state |
| `HANTEK_ERR_NO_MEMORY` | -1009 | Allocation failed |
| `HANTEK_ERR_FILE_IO` | -1010 | File operation failed |
| `HANTEK_ERR_FILE_FORMAT` | -1011 | Invalid file format |
| `HANTEK_ERR_INCOMPLETE_CALIBRATION` | -1012 | Required calibration entries missing |
| `HANTEK_ERR_SERIAL_MISMATCH` | -1013 | Calibration belongs to another device |
| `HANTEK_ERR_UNSUPPORTED_VERSION` | -1014 | Unsupported calibration file version |
| `HANTEK_ERR_BASELINE_MISMATCH` | -1015 | Runtime correction baseline differs |

Native libusb errors include -4 (`LIBUSB_ERROR_NO_DEVICE`) and -7 (`LIBUSB_ERROR_TIMEOUT`). Do not assume that every negative return value belongs to the library-specific range.

Use `hantek_strerror(int error)` for diagnostic messages. It handles library errors and recognized native libusb errors, with a fallback for unknown values. Applications should branch on numeric codes rather than diagnostic strings.

## 3. Device state machine

The device context is opaque to applications. The internal state definitions reside in `src/hantek_internal.h`.

| State | Meaning |
|---|---|
| CLOSED | No active device connection |
| OPEN | Device initialized, acquisition configuration not yet applied |
| CONFIGURED | Hardware configuration successfully applied |
| ERROR | Hardware state is uncertain; explicit recovery required |

```text
CLOSED -- open succeeds --> OPEN
OPEN -- configure succeeds --> CONFIGURED
CONFIGURED -- configure succeeds --> CONFIGURED
OPEN or CONFIGURED -- hardware configuration fails --> ERROR
CONFIGURED -- unrecoverable acquisition failure --> ERROR
CONFIGURED -- calibration restoration fails --> ERROR
OPEN, CONFIGURED or ERROR -- close --> CLOSED
```

Failed initialization returns the context to CLOSED. Repeated open is rejected. Invalid configuration is rejected before hardware programming. Cached device identification may remain available in ERROR, but it does not prove that the physical device is still connected.

The internal state accessor is intended for implementation and tests, not as a public application interface.

## 4. Configuration failures

`hantek_configure()` validates the requested configuration before issuing hardware commands. Invalid parameters do not invalidate an existing successful configuration.

Once hardware programming begins, the library cannot guarantee that a failed command leaves the previous configuration intact. It therefore enters ERROR on a hardware configuration failure. The cached configuration must not be treated as the actual hardware configuration in this state.

The application must close and reopen the device before configuring it again.

## 5. Acquisition failures

`hantek_capture()` uses a caller-owned waveform buffer. Validate the configuration, buffer capacity and timeout before starting acquisition. A failed capture must not be consumed as a valid waveform.

The internal extended acquisition function reports two additional properties:

```c
typedef struct {
    int cleanup_status;
    bool recovery_required;
} hantek_acquisition_result_t;
```

After an acquisition failure that requires cleanup, the implementation attempts a best-effort STOP command. The primary error is returned even if STOP also fails.

| Failure | Cleanup | Resulting state |
|---|---|---|
| Invalid arguments or insufficient buffer | No hardware operation required | Unchanged |
| Readiness polling deadline expires | STOP succeeds | CONFIGURED |
| Readiness polling deadline expires | STOP fails | ERROR |
| START, state query or readback fails | Best-effort STOP | ERROR |
| Transport timeout during communication | Best-effort STOP | ERROR |

Only expiration of the acquisition readiness polling deadline, followed by successful STOP, is classified as a recoverable acquisition timeout. A transport failure that happens to return the same numeric timeout code is not equivalent.

The acquisition timeout is not a strict wall-clock deadline for the complete operation. Individual USB transfers and cleanup may take additional time.

An untriggered frame is not itself an error. In automatic sweep mode, a successful acquisition may return an untriggered frame with fewer usable samples because stale samples are discarded.

## 6. Calibration transactions

All-range runtime zero calibration calculates new corrections in a temporary table. It saves the original configuration, measures the ranges, and attempts to restore the original configuration when safe.

The new table is committed only if both measurement and restoration succeed. Previously committed corrections are not replaced by partially completed measurements.

The public `hantek_zero_report_t` provides:

- `completed_ranges`: number of successfully completed ranges.
- `calibration_status`: primary calibration result.
- `restore_status`: configuration restoration result.
- `committed`: whether the pending corrections became active.
- Per-channel and per-range measurement diagnostics.

| Scenario | Calibration status | Restore status | Committed | State |
|---|---|---|---|---|
| Success | OK | OK | Yes | CONFIGURED |
| Saturation | BAD_CALIBRATION | OK | No | CONFIGURED |
| Recoverable readiness timeout | TIMEOUT | OK | No | CONFIGURED |
| Communication failure | Transport error | INVALID_STATE | No | ERROR |
| Restoration failure after valid measurements | OK | Transport error | No | ERROR |

The table describes the tested scenarios; other combinations of errors are possible. When measurement and restoration both fail, the primary measurement error takes precedence in the return value. Inspect the report to diagnose both failures.

A valid individual measurement in the report does not imply that its correction was committed. Always check `committed` and the returned status. Early argument rejection may not populate every diagnostic field.

## 7. Calibration file failures

Static offset and runtime zero file loading are transactional: invalid input must not partially replace the active calibration table.

Runtime files are checked for format version, device serial, baseline fingerprint, valid entries and duplicate records. A serial or baseline mismatch must be resolved by selecting the correct file or performing a new calibration, not by editing metadata to bypass validation.

Loading a new static offset baseline successfully invalidates existing runtime corrections. Load static calibration first, then compatible runtime corrections.

Runtime persistence uses a temporary file followed by rename, with file flushing and synchronization before replacement. This reduces the risk of a partially written destination file. It is not a guarantee of durability across every filesystem or power-loss scenario; parent directory synchronization is not implemented.

## 8. Application recovery procedure

When hardware state is uncertain:

1. Stop issuing acquisition and configuration requests.
2. Record the primary error and any available cleanup or restoration diagnostics.
3. Call `hantek_close()` to release the connection.
4. Reconnect the physical device if necessary.
5. Call `hantek_open()`.
6. Reload static offset calibration, if used.
7. Reload compatible runtime zero calibration, if available.
8. Apply the desired configuration.
9. Resume acquisition only after successful configuration.

Closing clears the in-memory calibration state. Preserve the desired configuration in application-owned storage and save successful runtime calibration before a failure occurs if it must survive reconnection.

`hantek_close()` is a void function. STOP during close is best effort; closing does not report a hardware cleanup status. A disconnected device may be impossible to stop, but host-side resources still need to be released.

## 9. Example recovery helper

The following example uses the public API and returns the first failure. A NULL calibration filename means that the corresponding load step is omitted. The caller must supply a valid saved configuration and an existing device context.

```c
#include "hantek.h"

static int recover_device(
    hantek_device_t *device,
    const hantek_config_t *saved_config,
    const char *offset_file,
    const char *zero_file)
{
    int rc;

    if (!device || !saved_config)
        return HANTEK_ERR_INVALID_PARAMETER;

    hantek_close(device);

    rc = hantek_open(device);
    if (rc != HANTEK_OK)
        return rc;

    if (offset_file) {
        rc = hantek_load_offset_calibration(
            device, offset_file);
        if (rc != HANTEK_OK)
            goto fail;
    }

    if (zero_file) {
        rc = hantek_zero_load(device, zero_file);
        if (rc != HANTEK_OK)
            goto fail;
    }

    rc = hantek_configure(device, saved_config);
    if (rc != HANTEK_OK)
        goto fail;

    return HANTEK_OK;

fail:
    hantek_close(device);
    return rc;
}
```

This is a conservative application policy: a calibration file failure also closes the device. An application may instead offer the user a choice to continue without runtime calibration. The example does not automatically retry or silently ignore incompatible calibration data.

## 10. Regression tests

The mock transport supports deterministic failure injection and generated acquisition responses. Tests verify invalid configuration rejection, insufficient buffers, readiness timeout, failed STOP, communication errors, timeout origin, and explicit close/open recovery.

The five calibration transaction scenarios in Section 6 passed on the development machine. Tests verify rollback of all 48 previously committed mode-4 corrections for saturation and recoverable timeout, as well as successful acquisition after recoverable timeout. For ERROR-state scenarios, tests verify that commit is rejected and unsafe operations are blocked; the public API does not expose retained corrections in ERROR.

Run the suite with:

```sh
cmake --build build
./build/test_device
ctest --test-dir build --output-on-failure
```

Hardware regression on the Hantek 6254BE confirmed five open/close cycles, triggered waveform acquisition, successful all-range zero calibration (48/48 corrections, 5.406 seconds), and persistence verification with zero scaling discrepancy.

## 11. Limitations and scope

- Mock failure injection does not establish behavior for every physical USB disconnect or firmware failure.
- No automatic reconnection or background acquisition recovery is implemented.
- The caller must serialize access to a device context.
- A successful STOP is a protocol-level cleanup result, not independent verification of every hardware register.
- Acquisition deadlines do not bound all USB transfer and cleanup durations.
- Calibration timestamp equality tests alone cannot detect changes occurring within the same second.

This document reflects the development history and reported regression results for the planned v0.1.0 release. It has not been audited against the latest complete source checkout. The recovery example has not been compiled independently.

## 12. Related documentation

- [Architecture](architecture.md)
- [Protocol](protocol.md)
- [Public API](public_api.md)
- [Calibration](calibration.md)
- [Testing](testing.md)
