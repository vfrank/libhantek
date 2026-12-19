# libhantek

A native C library for controlling Hantek 6000-series USB oscilloscopes on Linux.

The initial release targets the Hantek 6254BE and provides synchronous waveform acquisition, hardware configuration and device-specific vertical offset calibration without requiring Windows or a virtual machine.

**Release target:** v0.1.0

## Features

- C11 library with an opaque device context and explicit lifecycle management.
- USB communication through libusb-1.0, isolated behind a transport interface.
- Configurable channels, vertical ranges, coupling, bandwidth limit, timebase and edge triggering.
- Single-frame acquisition with caller-owned waveform buffers.
- Raw ADC sample access and conversion to input voltage.
- Factory calibration data reading and hardware correction.
- Device-specific static offset models and runtime zero correction.
- Transactional all-range zero calibration with configuration restoration.
- Persistent runtime corrections with serial number and baseline fingerprint validation.
- Explicit error recovery and automated tests using a mock transport.

## Supported hardware

| Property | Verified device |
| --- | --- |
| Model | Hantek 6254BE |
| Device family | 6000 |
| PCB version | V1.00 |
| FPGA version | 0xe003 |
| USB VID:PID | 04b5:6cde |
| Channels | 4 |
| ADC samples | 8-bit |
| Nominal frame length | 4096 samples per channel |
| Host platform | Linux (Fedora) |

Other Hantek 6000-series models may share parts of the protocol, but compatibility has not been established by this project. The nominal sampling intervals are derived from the implemented protocol; absolute high-speed sampling accuracy has not been independently verified.

## Dependencies

- C11 compiler (GCC or compatible)
- CMake
- pkg-config
- libusb-1.0 development headers and library
- Standard C library and math library

On Fedora:

```sh
sudo dnf install gcc cmake make pkgconf-pkg-config libusb1-devel
```

On Debian or Ubuntu:

```sh
sudo apt install build-essential cmake pkg-config libusb-1.0-0-dev
```

Python, NumPy, pandas and matplotlib are optional dependencies for the characterization and plotting tools, not for the C library.

## USB permissions

To allow a local desktop user to access the oscilloscope without running the application as root, create a udev rule:

```sh
sudo vi /etc/udev/rules.d/70-hantek.rules
```

Add:

```text
SUBSYSTEM=="usb", ATTR{idVendor}=="04b5", ATTR{idProduct}=="6cde", MODE="0660", TAG+="uaccess"
```

Reload the rules and reconnect the device:

```sh
sudo udevadm control --reload-rules
sudo udevadm trigger
lsusb -d 04b5:6cde
```

The `uaccess` tag is intended for an active local login session. Headless or remote deployments may require a suitable group-based permission rule.

## Build and test

From the project root:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The build produces a static library and test/example executables. Automated mock-based tests do not require a connected oscilloscope.

To check a physical device:

```sh
./build/test_open
./build/simple_capture
```

For a signal test, connect CH1 to the calibration output and select a suitable range and trigger level. Verify the physical probe attenuation matches the software's displayed probe multiplier.

## Minimal C example

```c
#include <stdio.h>
#include <stdint.h>
#include "hantek.h"

int main(void)
{
    hantek_device_t *device = NULL;
    hantek_config_t config;
    hantek_frame_t frame;
    uint8_t buffer[HANTEK_MAX_FRAME_BYTES];
    double voltage;
    int rc;

    rc = hantek_create(&device);
    if (rc != HANTEK_OK)
        goto done;

    rc = hantek_open(device);
    if (rc != HANTEK_OK)
        goto done;

    rc = hantek_config_default(&config);
    if (rc != HANTEK_OK)
        goto done;

    config.channels[0].vdiv = HANTEK_VDIV_100MV;
    config.trigger.level = 153;

    rc = hantek_configure(device, &config);
    if (rc != HANTEK_OK)
        goto done;

    rc = hantek_capture(device, buffer, sizeof(buffer),
                        2000, &frame);
    if (rc != HANTEK_OK)
        goto done;

    rc = hantek_frame_get_voltage(&frame, 0, 0, &voltage);
    if (rc != HANTEK_OK)
        goto done;

    printf("Samples: %u\n", (unsigned)frame.sample_count);
    printf("First sample: %.6f V\n", voltage);

done:
    if (rc != HANTEK_OK)
        fprintf(stderr, "%s (%d)\n", hantek_strerror(rc), rc);

    if (device != NULL)
        hantek_destroy(device);

    return rc == HANTEK_OK ? 0 : 1;
}
```

For a standalone application on Linux, after building the library, save the example as `example.c` and compile:

```sh
cc -std=c11 -Iinclude example.c build/libhantek.a \
    $(pkg-config --libs libusb-1.0) -lm -o example
```

The frame references the caller-owned buffer. Keep that buffer alive and unchanged while accessing the frame. Voltage values represent the oscilloscope input; external probe attenuation must be accounted for by the application.

## Calibration workflow

The library can operate without user-generated calibration files, using reference scaling and factory hardware calibration. For improved zero stability, use static offset coefficients characterized for the individual instrument.

To generate static offset coefficients, ground all four inputs and run:

```sh
./build/characterize_offset > offset.csv
python3 tools/analyze_offset.py offset.csv offset_coefficients.csv > offset_report.txt
```

This is an extended characterization procedure, not a routine startup step. Do not reuse another instrument's static offset coefficients without validation.

For routine runtime zero calibration, disconnect external signals and ground all four inputs:

```sh
./build/quick_zero offset_coefficients.csv runtime_zero.csv > quick_zero_report.csv
```

The quick calibration measures all four channels across all 12 vertical ranges in ADC mode 4. It does not write to the oscilloscope EEPROM. The runtime file is bound to the device serial number and effective static zero baseline.

Verify persistence in a separate process with the inputs still grounded:

```sh
./build/validate_zero_persistence offset_coefficients.csv runtime_zero.csv > persistence_report.csv
```

Applications should load static offset coefficients before loading runtime corrections. Loading a new static baseline invalidates existing runtime corrections. Recalibrate when zero stability becomes inadequate, for example after significant temperature changes.

## Error recovery

Public operations return `HANTEK_OK` on success or a negative error code. Use `hantek_strerror()` for diagnostics.

Invalid parameters and rejected calibration files do not normally require reopening the device. A readiness timeout with successful acquisition cleanup is recoverable. Communication failures and partial hardware configuration failures may require explicit recovery:

1. Close the device.
2. Reopen it after checking the USB connection.
3. Reload the required calibration files.
4. Reapply the desired configuration.
5. Resume acquisition.

Do not continue issuing hardware operations after an unrecoverable failure. See [Error handling](docs/error_handling.md) for details.

## Project layout

```text
libhantek/
  include/       Public C headers
  src/           Library implementation and transport layers
  tests/         Automated tests and device fixtures
  examples/      Hardware utilities and usage examples
  tools/         Characterization and analysis scripts
  docs/          Detailed technical documentation
  CMakeLists.txt
  README.md
```

## Documentation

| Document | Contents |
| --- | --- |
| [Architecture](docs/architecture.md) | Layers, modules, ownership and lifecycle |
| [Protocol](docs/protocol.md) | Reverse-engineered USB commands and data formats |
| [Public API](docs/public_api.md) | Application-facing functions and data types |
| [Calibration](docs/calibration.md) | Scaling models, characterization and runtime corrections |
| [Error handling](docs/error_handling.md) | Error codes, state transitions and recovery |
| [Testing](docs/testing.md) | Automated tests and hardware regression procedures |

## Hardware validation

The final reported regression run on the Hantek 6254BE passed all four planned scenarios:

| Test | Result |
| --- | --- |
| Device lifecycle | Five successful open/close cycles |
| Waveform acquisition | 4096 samples, triggered, nominal 800 ns interval |
| Runtime zero calibration | 48/48 valid coefficients in 5.406 s |
| Persistence | 48/48 corrections loaded, zero scaling discrepancy |

In the persistence test, RMS zero offset decreased from 3.795049 to 0.580549 ADC counts (84.7% reduction), with 45 of 48 comparisons within one ADC count. These are results for one instrument under the tested conditions, not guaranteed specifications for every device.

## Current limitations

- Synchronous single-frame acquisition; no continuous streaming API or GUI.
- No internal thread synchronization; serialize operations on a device context.
- Absolute gain accuracy has not been calibrated against a precision reference.
- High-speed trigger position and actual sampling frequency require further verification.
- Quick all-range zero calibration covers ADC mode 4, not modes 1 and 2.
- The static offset CSV is device-specific; its serial identity is not automatically validated by the static CSV loader.
- Compatibility with other models and operating systems is not verified.

## References and acknowledgments

The protocol implementation draws on reverse-engineering work in:

- [pvachon/libhantek6xx4](https://github.com/pvachon/libhantek6xx4)
- [DKrepsky/hantek6xx4-lib](https://github.com/DKrepsky/hantek6xx4-lib)

Retain the applicable upstream copyright and license notices for reused or adapted code. Consult the repository license files for the applicable terms. This README does not establish a new license.

This is an independent project and is not an official Hantek product.
