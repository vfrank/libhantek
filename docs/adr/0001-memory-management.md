# ADR-0001: Memory Management and Device Context

**Status:** Accepted  
**Project:** libhantek

## Context

The library must provide a convenient public API while maintaining predictable memory usage and avoiding unnecessary allocation overhead during waveform acquisition.

## Decision

1. The public device context shall be represented by an opaque type.
2. Dynamic memory allocation is permitted in the public API and device lifecycle management.
3. Device creation and hardware connection shall be separate operations.
4. Lower-level modules shall not perform explicit dynamic memory allocation.
5. All memory required by acquisition shall be prepared before acquisition begins.
6. Waveform buffers shall be owned and provided by the caller.
7. Frame descriptors shall reference caller-owned waveform memory without copying it.
8. The library shall not use mutable global state.
9. Device instances shall maintain independent state.
10. Thread synchronization shall initially be the caller's responsibility.

## Rationale

- Avoid allocation overhead and latency variation in the acquisition path.
- Preserve encapsulation of internal implementation details.
- Simplify resource ownership and cleanup.
- Support static and dynamically allocated waveform buffers.
- Enable future double buffering and continuous acquisition.
- Allow internal implementation changes without exposing private structures.

## Consequences

- Device context creation may fail due to insufficient memory.
- Applications must manage waveform buffer lifetime.
- Lower-level modules must use preallocated or caller-provided storage.
- The public API must define clear ownership and lifecycle rules.
- Internal allocations performed by external dependencies, including libusb, are outside this policy.
- The allocation policy does not guarantee hard real-time behavior.
