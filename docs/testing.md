# libhantek - Testing and validation

Target release: v0.1.0

## 1. Purpose

The test strategy separates deterministic software verification from physical
instrument validation. Automated tests do not require an oscilloscope. Hardware
examples verify communication, acquisition and calibration on the actual device.
Neither approach alone establishes absolute measurement accuracy.

## 2. Building and running tests

On Fedora, install the build dependencies if necessary:

```sh
sudo dnf install gcc cmake make pkgconf-pkg-config libusb1-devel
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Run an individual test executable for more detailed diagnostics:

```sh
./build/test_device
./build/test_acquisition
ctest --test-dir build -N
```

The last command lists the tests registered in the current checkout. Hardware
examples are run manually and must not be treated as unattended unit tests.

## 3. Test coverage by module

| Test executable | Responsibility |
| --- | --- |
| test_protocol | Command framing, protocol responses and encoding |
| test_configure | Hardware configuration command sequence |
| test_acquisition | Frame acquisition, channel mapping, partial reads and cleanup |
| test_device | Device lifecycle, state transitions and calibration transactions |
| test_scaling | ADC-to-voltage conversion and calibration selection |
| test_vertical_calibration | Calibration table indexing and validation |
| test_calibration_csv | Static offset file loading and validation |
| test_zero_correction | Runtime correction storage and application |
| test_statistics | Running statistics and population standard deviation |
| test_zero_measurement | Frame statistics, saturation and correction calculation |
| test_zero_csv | Runtime persistence, validation and transactional loading |
| test_calibration_fingerprint | Effective baseline fingerprint calculation |
| test_error | Error code descriptions |

These are the 13 test executables established during development. Consult the
current CMakeLists.txt for exact CTest registration names.

## 4. Mock transport

The production protocol layer depends on `transport_t`, not directly on libusb.
The mock implementation supplies the same transport operations as USB:

- Control input and output.
- Bulk input and output.
- Delay and monotonic time.

The mock records operation type, request, value, length and a bounded copy of
outgoing data. Delays advance simulated time rather than sleeping. This permits
repeatable timeout tests without real hardware or wall-clock delays.

The trace capacity is 4096 calls in the tested implementation. The mock supports
scripted bulk responses, registered control responses, strict response checking
and two indexed failure injections. Scripted response buffers are borrowed and
must remain valid until consumed.

`transport_mock_reset_trace()` resets the trace and indexed failure injections;
it does not reset the entire simulated device or response generator.

## 5. Device fixture and acquisition simulator

The fixture in `tests/device_fixture.c` provides valid initialization responses,
including device identification, FPGA version and synthetic factory calibration.
It opens a device through the internal borrowed-transport interface rather than
opening USB hardware.

The acquisition simulator is embedded in `device_fixture_t` as an independent
`acquisition_simulator_t` structure. Its state includes the sample code, frame
counter, readiness flag and thresholds for saturation, timeout and communication
failure. Each fixture owns its own simulator state.

The generator responds to the most recent bulk command:

| Command | Simulated response |
| --- | --- |
| 0x06 | Acquisition state: ready/triggered or not ready |
| 0x0D | Trigger and end addresses |
| 0x05 | Waveform bytes containing a constant ADC code |

Scripted responses take precedence over generated responses. The generator
assumes a complete waveform read in one operation; partial-read behavior is
covered separately by acquisition tests. It is not an analog hardware model.

`device_fixture_enable_acquisition()` resets simulator state and disables prior
failure thresholds. The saturation, timeout and failure setters allow a fault
to begin after a specified number of generated frames.

## 6. Acquisition and lifecycle tests

Acquisition tests cover all 15 nonempty channel masks, triggered and untriggered
frames, sample indexing, buffer capacity, partial reads, zero-length reads,
address wraparound and transport failures. Untriggered frames discard 16 initial
samples in the current implementation.

Lifecycle tests verify creation, opening, configuration, closing, invalid state
rejection and explicit recovery. Invalid arguments must not cause unnecessary
transport traffic.

A readiness timeout followed by a successful STOP leaves the device CONFIGURED.
A transport failure, failed STOP or partially failed hardware configuration
requires the ERROR state. A transport timeout is not equivalent to a readiness
timeout. Tests distinguish these cases and preserve the primary error when
cleanup also fails.

## 7. Calibration transaction tests

The all-range runtime calibration measures four channels in ADC mode 4 across
12 vertical ranges. Each range uses one settling frame and five measurement
frames, for a total of 72 acquisitions on success. The 48 new corrections are
committed only after measurement and restoration of the original configuration
both succeed.

| Scenario | Completed ranges | Commit | Final state |
| --- | ---: | --- | --- |
| Successful calibration | 12 | Yes | CONFIGURED |
| Saturation in second range | 1 | No | CONFIGURED |
| Recoverable readiness timeout in second range | 1 | No | CONFIGURED |
| Communication failure in second range | 1 | No | ERROR |
| Configuration restoration failure | 12 | No | ERROR |

All five scenarios passed on the development machine. Recoverable rollback tests
compare all 48 previously committed corrections and the timestamp. The timeout
test also verifies subsequent acquisition and application of the old correction.
The timestamp comparison alone cannot detect a change within the same second.

Unrecoverable failure tests verify the report, ERROR state, rejection of unsafe
operations and, for the communication failure case, explicit close/open recovery.
The public API does not expose the retained correction table in ERROR, so these
tests do not directly inspect that table in the failed state.

The restoration failure test discovers the restoration boundary from a successful
trace and injects a failure on a second run. This avoids a fixed call index but
assumes the current single-read waveform simulator and restoration sequence.

## 8. Calibration file tests

Static offset loading tests validate complete coverage of channel, range and ADC
mode combinations, reject duplicates and invalid records, and verify that a
failed load does not replace the existing table.

Runtime CSV tests verify serialization, loading, serial matching, supported
format version, baseline fingerprint matching and rejection of malformed or
duplicate entries. Failed loads must preserve the existing corrections.

Fingerprint tests verify that the effective zero baseline determines the hash;
gain-only changes do not invalidate runtime zero corrections. Runtime files
must be loaded after the corresponding static offset calibration.

## 9. Hardware test preparation

Validated instrument: Hantek 6254BE, device name 6000, PCB V1.00, revision 100,
serial 64C23442. USB VID/PID: 04b5:6cde.

Use the normal unprivileged USB access configuration. If necessary, install a
udev rule such as the following in `/etc/udev/rules.d/70-hantek.rules`:

```text
SUBSYSTEM=="usb", ATTR{idVendor}=="04b5", ATTR{idProduct}=="6cde", MODE="0660", TAG+="uaccess"
```

Reload rules and reconnect the instrument. Disconnect external signals before
zero calibration and ground all four inputs. Use the calibration output and
correct probe attenuation for waveform tests. Do not write factory EEPROM data.

## 10. Hardware regression procedure and results

### A. Device initialization

```sh
./build/test_open
```

Acceptance: five successful open/close cycles using one device context,
consistent identification, repeated open rejected, context destroyed.

Result: PASS, all five cycles completed.

### B. Waveform acquisition

Connect CH1 to the calibration output with the probe at x10. Use 100 mV/div,
vertical position 128, timebase index 15 and rising auto trigger level 153.
Check the example configuration before running:

```sh
./build/simple_capture
```

| Measurement | Final result |
| --- | ---: |
| Samples | 4096 |
| Sample interval | 800 ns |
| Triggered | Yes |
| ADC minimum / maximum | 125 / 178 |
| ADC peak-to-peak | 53 counts |
| ADC standard deviation | 25.448273 counts |
| Input peak-to-peak | 0.2195 V |
| Probe-adjusted peak-to-peak | 2.1946 V |

Result: PASS. The earlier independent calibration output measurement was about
2.12 Vpp at 999 Hz. The amplitude difference is about 3.5 percent; this is not
an absolute gain accuracy specification. Earlier flat and clipped captures
were observed during this regression, but their exact cause was not confirmed.

### C. Runtime zero calibration

Ground all four inputs. The static offset file must belong to this instrument.
Use a separate output filename if an existing runtime file must be preserved.

```sh
./build/quick_zero offset_coefficients.csv runtime_zero.csv > quick_zero_report.csv
```

| Measurement | Final result |
| --- | ---: |
| ADC mode | 4 |
| Completed ranges | 12 / 12 |
| Valid coefficients | 48 / 48 |
| Saturated channels | 0 |
| Processed samples | 979200 |
| Calibration status | 0 |
| Restore status | 0 |
| Committed | Yes |
| Execution time | 5.406 s |
| Configuration restoration | PASS |
| Active CH1 correction | -1.438213 counts |

Result: PASS. The elapsed time meets the project target of approximately ten
seconds or less under normal conditions; it is not a guaranteed deadline.

### D. Runtime persistence

Keep all four inputs grounded and start a separate process:

```sh
./build/validate_zero_persistence offset_coefficients.csv runtime_zero.csv > persistence_report.csv
```

| Measurement | Final result |
| --- | ---: |
| Loaded corrections | 48 / 48 |
| Valid comparisons | 48 |
| Saturated comparisons | 0 |
| Maximum scaling error | 0 counts |
| RMS error before | 3.795049 counts |
| RMS error after | 0.580549 counts |
| Maximum error before | 15.369479 counts |
| Maximum error after | 2.302598 counts |
| Improved entries | 40 / 48 |
| Within one ADC count | 45 / 48 |

Result: PASS. RMS error decreased by approximately 84.7 percent. The zero
scaling discrepancy confirms correct application of the persisted corrections
in this run, not perfect physical zero accuracy.

## 11. Acceptance and release checklist

- [ ] Clean build with no new compiler warnings.
- [ ] All registered CTest tests pass.
- [ ] All five calibration transaction scenarios pass.
- [ ] Simulator refactoring introduces no test regressions.
- [ ] Hardware tests A through D pass.
- [ ] Calibration files and reports are retained for comparison.
- [ ] Known limitations are documented before tagging a release.

The development history records successful automated tests, simulator
refactoring and all four final hardware tests. Repeat this checklist against
the exact release checkout before tagging it.

## 12. Limitations and future testing

The current tests do not establish absolute gain accuracy, independent sampling
frequency accuracy, high-speed trigger position accuracy, continuous streaming
behavior, multithreaded safety or compatibility with every Hantek model.
Physical USB disconnect and cleanup failure behavior are covered by simulation;
that is not equivalent to exhaustive hardware fault testing.

Future work should include independent gain and timing measurements, repeated
hardware captures across ADC modes, real disconnect/reconnect testing and
sanitizer runs. These are proposed extensions, not completed validation.

## 13. Related documentation

- [Architecture](architecture.md)
- [Protocol](protocol.md)
- [Public API](public_api.md)
- [Calibration](calibration.md)
- [Error handling](error_handling.md)

This document records the development history and reported test results. It has
not been independently audited against the final source checkout.
