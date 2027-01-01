# Changelog

## Unreleased

## 0.1.0

Initial development release of the C11 Hantek USB oscilloscope library.

### Added

- Device lifecycle management, a libusb transport and mock transport for hardware-free testing.
- Configurable channels, vertical ranges, coupling, bandwidth limit, timebase and edge triggering.
- Synchronous waveform capture with caller-owned buffers, ADC sample access and voltage conversion.
- Factory calibration reading, device-specific static offset models and runtime zero correction.
- Quick zero calibration (48 coefficients) and full zero calibration (288 coefficients), with transactional updates and configuration restoration.
- Persistent runtime corrections with device serial and static baseline validation, plus calibration coverage reporting.
- Command-line examples and calibration characterization and validation utilities.
- Installable CMake package with the `libhantek::hantek` target and build-tree package support.
- Automated regression tests, package consumer checks and CI on Ubuntu 22.04 and 24.04.
- Documentation of architecture, protocol, public API, calibration, error handling and testing.

### Validation and limitations

- Hardware tested with a Hantek 6254BE. Other models are not verified.
- Full zero calibration produced 288 valid coefficients on the tested instrument. Independent validation reduced RMS zero error from 5.853 to 0.744 ADC counts across 576 comparisons.
- Acquisition is synchronous; serialize calls on a device context. Continuous streaming and absolute gain calibration are not provided.
- This is a pre-1.0 release; the public API may change.
