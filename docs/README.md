# libhantek documentation

Start with the [project README](../README.md) for supported hardware, build and installation instructions, a C API example, calibration workflows and validation results.

## Technical documentation

| Document | Contents |
| --- | --- |
| [Architecture](architecture.md) | Layers, modules, ownership and lifecycle |
| [Protocol](protocol.md) | Reverse-engineered USB commands and data formats |
| [Public API](public_api.md) | Application-facing functions and data types |
| [Calibration](calibration.md) | Scaling models, characterization and runtime corrections |
| [Error handling](error_handling.md) | Error codes, state transitions and recovery |
| [Testing](testing.md) | Automated tests and hardware regression procedures |

## Architecture decisions

- [ADR 0001 — Memory management](adr/0001-memory-management.md)

The individual technical documents may describe earlier development stages. Refer to the current public headers and tests for the latest interfaces and calibration behavior.
