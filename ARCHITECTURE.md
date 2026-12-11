# libhantek architecture

`libhantek` is a C11 static library for controlling a Hantek USB oscilloscope and capturing waveforms. The examples target the Hantek 6254BE, and the USB backend matches vendor and product IDs `04b5:6cde`. The transport interface lets the same protocol, configuration, and acquisition code run over real USB in the examples and a scripted mock in the tests.

## Modules

| Module | Responsibility |
| --- | --- |
| [Transport interface](src/transport.h) | Defines callbacks for control and bulk transfers, delays, and a monotonic clock. Each transport instance carries its own context. |
| [USB backend](src/transport_usb.c) | Discovers the device, claims its USB interface, and performs synchronous transfers through libusb. It uses caller-provided scratch space for reads that require packet alignment. |
| [Protocol](src/protocol.c) | Encodes device commands and parses responses. It handles the preamble and readiness exchange, device identity, SPI writes, trigger settings, and capture-buffer commands. |
| [Configuration](src/config.c) | Validates channel, trigger, and timebase settings. It derives channel masks, ADC operating modes, and sample intervals. The current configuration requires 4,096 sample positions per capture. |
| [Hardware setup](src/hardware.c) and [calibration](src/calibration.c) | Translate settings and device calibration tables into ADC, relay, timing, and trigger commands. Hardware setup uses the PCB revision and FPGA version when selecting device settings. |
| [Acquisition](src/acquisition.c) | Starts a capture, polls until data is ready, computes the read address in device RAM, and accumulates partial reads into caller-owned storage. The frame references that storage and exposes raw 8-bit ADC samples along with timing and trigger metadata. |
| [Mock backend](src/transport_mock.c) | Records transfers, supplies scripted responses, injects failures, and simulates elapsed time for deterministic tests. |

## Capture flow

The [capture example](examples/capture.c) opens USB, binds the USB transport to the protocol, resets the device, and reads its identity and calibration tables. It then initializes and configures the hardware, captures a frame into a caller-owned buffer, writes the samples to CSV, and closes the device. The example assembles the library's lower-level modules directly.

## Dependencies and API status

- **Build and runtime.** [CMake](CMakeLists.txt) requires version 3.16 or newer and builds the `hantek` static target with C11. It discovers `libusb-1.0` through `pkg-config` and links the math library (`libm`). The USB backend also uses POSIX clock and sleep functions.
- **Examples and tests.** CMake builds `capture`, `reset`, and `test_transport` as hardware-facing examples. CTest registers three mock-backed suites covering protocol commands, hardware configuration, and acquisition. The acquisition suite covers all 15 nonempty channel masks, partial reads, buffer wraparound, communication errors, and timeouts. The standalone [plotting script](examples/plot.py) uses NumPy and Matplotlib to display captured CSV data.
- **Public API.** The only header under `include/` is [hantek_error.h](include/hantek_error.h). Functional headers live under `src/`, and the examples include them directly. The [memory-management ADR](docs/adr/0001-memory-management.md) specifies an opaque device context and separate creation and connection operations. Those lifecycle APIs are still pending. Caller-owned waveform buffers and frame descriptors that reference them are already implemented.
