# libhantek Architecture

**Target version:** 0.1.0  
**Language:** C11  
**Verified hardware:** Hantek 6254BE  
**Host platform:** Linux, libusb-1.0

## 1. Purpose and scope

libhantek is a native C library for controlling Hantek 6000-series USB oscilloscopes. The current implementation has been tested on the 6254BE; compatibility with other models is not established.

The library provides device initialization, hardware configuration, synchronous waveform acquisition, ADC-to-voltage conversion, host-side vertical offset calibration, persistent runtime zero correction and explicit error recovery. User interfaces and application-specific signal processing are outside the library.

## 2. Design principles

- Separate hardware protocol from physical transport.
- Keep the public API independent of libusb.
- Use an opaque device context to encapsulate mutable device state.
- Allocate library-owned device memory at context creation; avoid explicit dynamic allocation in acquisition and low-level protocol paths.
- Use caller-owned waveform buffers.
- Keep calibration changes transactional.
- Propagate errors explicitly; do not silently retry failed hardware operations.
- Support deterministic testing without physical hardware.

## 3. Layered architecture

```text
        Application / CLI / future GUI
                     |
              Public API (hantek.h)
                     |
          Device context (hantek.c)
                     |
    +----------------+----------------+
    |                |                |
 Configuration   Acquisition      Calibration
    |                |          and scaling
    |                |                |
    +----------------+----------------+
                     |
             Hardware / protocol
                     |
            Transport interface
                 /       \
          USB transport   Mock transport
                 |              |
           Physical scope   Test fixture
```

The diagram is conceptual: calibration and scaling are host-side computations, and do not all depend directly on the protocol layer. The protocol uses the abstract transport interface rather than libusb directly.

## 4. Source organization

| Module | Responsibility |
| --- | --- |
| `include/hantek.h` | Public API and opaque device handle |
| `include/hantek_types.h` | Configuration, frame, scaling and calibration report types |
| `include/hantek_error.h` | Error codes and error descriptions |
| `src/hantek.c` | Device lifecycle, orchestration, state transitions and calibration transactions |
| `src/hantek_internal.h` | Private device state and test transport injection interface |
| `src/config.c` | Defaults, validation, channel modes and sample interval calculations |
| `src/hardware.c` | Hardware initialization and configuration sequencing |
| `src/protocol.c` | Command encoding, device queries and acquisition control |
| `src/transport.h` | Abstract transport operations and context |
| `src/transport_usb.c` | libusb implementation |
| `src/acquisition.c` | Capture sequencing, waveform layout and sample access |
| `src/calibration.c` | Factory calibration decoding and hardware calibration parameters |
| `src/scaling.c` | ADC-to-voltage conversion and effective scaling |
| `src/vertical_calibration.c` | Device-specific offset and gain model storage |
| `src/calibration_csv.c` | Static offset coefficient import |
| `src/zero_correction.c` | Runtime zero correction table |
| `src/statistics.c` | Incremental sample statistics |
| `src/zero_measurement.c` | Zero measurement accumulation and validation |
| `src/zero_csv.c` | Runtime correction persistence |
| `src/calibration_fingerprint.c` | Static zero baseline compatibility fingerprint |
| `src/hantek_error.c` | Library and transport error descriptions |
| `src/transport_mock.c` | Test transport and fault injection |
| `tests/device_fixture.c` | Simulated device initialization and acquisition responses |
| `examples/` | Hardware diagnostics and example applications |

## 5. Device lifecycle

The public device handle is opaque. Applications create a context, open the hardware, configure it, acquire data, close the hardware and destroy the context.

```text
create -> CLOSED -> open -> OPEN -> configure -> CONFIGURED
             ^                |                    |
             |                |                    | capture
             |                |                    v
             |                |                CONFIGURED
             |                |                    |
             |                +---- failure -------+--> ERROR
             |                                           |
             +---------------- close --------------------+

CLOSED -> destroy -> context released
```

| State | Meaning |
| --- | --- |
| CLOSED | Context exists; no active device connection |
| OPEN | Device initialized; acquisition configuration not yet established |
| CONFIGURED | Valid hardware configuration established; capture permitted |
| ERROR | Hardware state cannot be trusted; explicit recovery required |

Closing an OPEN or CONFIGURED device also returns it to CLOSED. Failed initialization leaves the context CLOSED. Invalid arguments and host-side validation errors do not by themselves invalidate hardware state. A failed hardware configuration or unrecoverable acquisition failure enters ERROR.

Recovery consists of closing, reopening, reloading applicable host calibration and configuring the device again. The library does not automatically reconnect. Cached device identification remains available in ERROR, but hardware-dependent operations are rejected.

## 6. Transport abstraction

The transport consists of an operations table and an opaque implementation context. Operations include control input/output, bulk input/output, delay and monotonic time.

Read operations return a nonnegative byte count or a negative error. Write operations return zero on success or a negative error. Timing operations allow the same acquisition logic to run with real USB timing or simulated time.

The USB implementation owns the libusb context and device handle. For the tested device it uses VID 0x04B5, PID 0x6CDE, interface 0, bulk OUT endpoint 0x02 and bulk IN endpoint 0x86. High-speed USB packets are 512 bytes. The implementation handles packet-aligned transfers and uses scratch storage where necessary.

The mock implementation records operations, supplies scripted or generated responses, advances simulated time and supports fault injection. The internal transport injection interface borrows the supplied transport; the caller must keep it alive for the duration of its use.

## 7. Configuration and acquisition

Configuration is validated before hardware writes begin. The hardware layer translates the requested channel settings, timebase, trigger and horizontal position into protocol operations. The device context records the configuration only after successful completion.

A synchronous capture performs the following steps:

1. Validate device state, configuration, timeout and caller buffer capacity.
2. Prepare a snapshot of effective channel scaling.
3. Start acquisition and poll device readiness using monotonic time.
4. Read buffer status and determine the waveform read address.
5. Read waveform data into the caller's buffer.
6. Populate frame metadata, including channel mask, stride, sample count, interval, trigger information and scaling.

The current acquisition buffer contains 4096 sample positions. One enabled channel uses a stride of one byte, two use two bytes, and three or four use four bytes. The maximum raw frame buffer is 16384 bytes. ADC hardware mode (1, 2 or 4) is a separate property determined by channel count and timebase; it is not necessarily identical to the returned waveform stride.

For untriggered captures the first 16 potentially stale sample positions are excluded from the logical frame, yielding 4080 usable samples. The underlying raw buffer still contains the original data. Applications should use frame accessors instead of assuming physical channel ordering or ignoring the skip count.

The acquisition timeout bounds readiness polling, not the total wall-clock duration of all USB operations. High-speed trigger position and actual sampling frequency have not been independently verified across all configurations.

## 8. Memory ownership and concurrency

| Resource | Owner | Lifetime |
| --- | --- | --- |
| Opaque device context | Library | create to destroy |
| USB context and handle | USB transport | open to close |
| Factory and host calibration tables | Device context | Internal device lifecycle |
| USB scratch storage | Device context | Context lifetime |
| Waveform buffer | Application | Application controlled |
| Frame descriptor | Application | Application controlled |
| Injected mock transport | Test caller | Must outlive borrowed use |

A frame references the caller's waveform buffer; it does not own or copy that buffer. Reusing the buffer overwrites the waveform associated with earlier frames. Scaling metadata is stored by value in the frame so subsequent configuration or calibration changes do not alter its scaling snapshot.

The library has no intentional global mutable device state and does not create acquisition worker threads. It does not provide internal synchronization for concurrent operations on the same context. Applications must serialize such operations. External dependencies and file I/O may allocate memory internally; the library does not promise a globally allocation-free execution environment.

## 9. Calibration architecture

Calibration is separated into three layers:

- **Factory calibration:** device-resident calibration data read during initialization and used to configure hardware. The implemented host calibration workflow does not write EEPROM.
- **Static vertical calibration:** host-side models indexed by channel, vertical range and ADC mode. Offset models describe zero code as a linear function of vertical position over a measured interval. Outside that interval, reference scaling is used. Gain calibration storage exists, but device-specific absolute gain characterization is deferred.
- **Runtime zero correction:** additive ADC-count corrections indexed by channel, range and ADC mode, applied on top of the effective static zero baseline.

The effective conversion is:

```text
zero_effective = zero_baseline + runtime_correction
voltage = (adc_code - zero_effective) * volts_per_count
```

Runtime corrections are applied when a matching valid entry exists. The quick calibration procedure measures mode 4 at position 128, DC coupling, full bandwidth and a fixed timebase. It covers all four channels and twelve ranges, producing 48 corrections. For each range it discards one settling frame and measures five frames, for 72 captures in total.

The correction table is prepared separately from the active table. New coefficients are committed only when all required measurements succeed and the original configuration is restored successfully. Saturated measurements are rejected. A recoverable failure preserves previously committed corrections; an unrecoverable hardware failure requires explicit recovery.

Runtime correction files use CSV format version 2, including device serial, timestamp and a fingerprint of the effective static zero baseline at position 128. Loading checks compatibility before replacing the active table. Saving uses a temporary file followed by rename. This protects against ordinary partial writes, but does not guarantee durability under every power-loss scenario.

The fingerprint is a compatibility check, not a cryptographic authentication mechanism. Static offset CSV files do not independently verify device identity; applications must select the appropriate device-specific file. Loading a new static offset table invalidates existing runtime corrections.

## 10. Error handling

Public functions report explicit status codes. Library-specific errors and native libusb errors can be converted to descriptions with `hantek_strerror()`.

| Failure | Expected behavior |
| --- | --- |
| Invalid configuration or insufficient buffer | Reject before hardware changes |
| Invalid calibration file or incompatible baseline | Reject without replacing active calibration |
| Readiness timeout with successful STOP | Return timeout; retain CONFIGURED state |
| Readiness timeout with failed STOP | Enter ERROR |
| Acquisition communication or protocol failure | Attempt STOP; preserve primary error; enter ERROR |
| Partial hardware configuration failure | Enter ERROR |
| Calibration saturation with successful restoration | Reject transaction; retain previous calibration |
| Calibration restoration failure | Reject transaction; enter ERROR |

The calibration report distinguishes measurement status, restoration status and whether the transaction was committed. Valid measurement results alone do not imply a successful calibration transaction.

## 11. Testing architecture

Unit tests exercise protocol encoding, configuration validation, acquisition, scaling, calibration tables, CSV persistence, statistics, fingerprints and error handling. Device-level tests inject a mock transport through the internal interface. The acquisition simulator keeps its mutable state inside a fixture-owned structure and supports saturation, readiness timeout and communication failure after a specified number of frames.

All five calibration transaction scenarios passed on the development machine: success, saturation rollback, recoverable timeout rollback, unrecoverable communication failure and configuration restoration failure. The simulator refactoring also passed the existing regression tests.

The final physical-device regression covered:

| Test | Observed result |
| --- | --- |
| Device lifecycle | Five successful open/close cycles |
| Waveform acquisition | 4096 samples, 800 ns interval, triggered, 53 ADC counts peak-to-peak |
| Quick zero calibration | 48/48 valid coefficients, no saturation, 5.406 seconds, restoration successful |
| Persistence | 48/48 loaded, zero scaling discrepancy, RMS offset reduced from 3.795049 to 0.580549 ADC counts |

The final persistence test reduced RMS offset by approximately 84.7%, with 45 of 48 entries within one ADC count. These are observations from one tested device, not guaranteed accuracy specifications. Earlier flat and clipped waveform observations were resolved for the final capture, but their exact cause was not established.

## 12. Known limitations and future work

- Absolute gain calibration and traceable voltage accuracy remain unverified.
- Trigger position accuracy at high sampling rates requires further investigation.
- Actual sampling frequency has not been independently verified across all modes.
- Quick zero calibration covers mode 4 only; it is not a full characterization of every operating condition.
- Thermal drift and analog repeatability limit the useful lifetime of zero corrections.
- The current API is synchronous; continuous streaming, asynchronous acquisition and GUI integration are future work.
- The USB scratch-buffer strategy may need improvement for large unaligned partial reads.
- Compatibility with other oscilloscope models and operating systems is not established.

## 13. Architectural boundary

The library is responsible for communicating with the instrument, managing its state, acquiring samples and providing consistent conversion metadata. Applications are responsible for user interaction, probe attenuation, waveform visualization, measurement algorithms, acquisition scheduling and selection of appropriate calibration files.

This separation allows future command-line and graphical applications to use the same tested hardware-control implementation without duplicating protocol logic.
