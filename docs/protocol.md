# Hantek 6000-series communication protocol

## 1. Scope

This document describes the protocol subset implemented by libhantek v0.1.0 for the Hantek 6254BE. It is a reverse-engineered protocol, not an official manufacturer specification. Hardware regression tests were performed on device 64C23442, PCB V1.00, FPGA 0xE003. Compatibility with other models and firmware revisions is not established.

All hexadecimal byte sequences below are in transmission order. Multi-byte integer fields are little-endian unless stated otherwise. Reserved bytes are transmitted as zero where shown. Unknown fields must not be assumed to have no effect.

## 2. USB transport

| Property | Value |
|---|---|
| Vendor ID | 0x04B5 |
| Product ID | 0x6CDE |
| Interface | 0 |
| Bulk OUT endpoint | 0x02 |
| Bulk IN endpoint | 0x86 |
| High-speed packet size | 512 bytes |
| Full-speed packet size | 64 bytes |
| Control IN request type | 0xC0 |
| Control OUT request type | 0x40 |
| Control index | 0 |
| Default USB transfer timeout | 2000 ms |

The USB backend claims interface 0 and exposes synchronous control and bulk operations through transport_t. Reads return a byte count or a negative error; writes return zero on success or a negative error. Short writes are errors.

The USB backend rounds bulk IN requests to a multiple of 512 bytes and uses caller-provided scratch storage when needed. The current backend is primarily validated for high-speed USB. Partial unaligned reads may require more scratch space than the current device context provides.

## 3. Command framing

Before sending a bulk command, the protocol layer performs:

1. Control OUT request 0xB3, value 0, payload `0F 03 03 03 00 00 00 00 00 00`.
2. Control IN request 0xB2, value 0, requesting 10 bytes.
3. Bulk OUT containing the command bytes.
4. Bulk IN if the command expects a response.

The first byte of the 0xB2 response selects the protocol packet size: nonzero selects 512 bytes, zero selects 64 bytes. This interpretation follows the reference implementation. It is not a substitute for acquisition readiness polling.

The protocol query helper uses a response buffer of at least 512 bytes. Commands and responses must be serialized; concurrent transactions on one device are unsupported.

## 4. Device information and calibration areas

These reads use vendor control transfers rather than ordinary bulk commands.

| Request | Value | Length | Purpose |
|---|---|---:|---|
| 0xA2 | 0x1580 | 71 | Device information |
| 0xA2 | 0x1600 | 1154 | Factory position calibration |
| 0xA2 | 0x1B00 | 578 | Factory amplitude calibration |
| 0xE3 | 0x15F0 | 4 | Driver version (BCD) |

Device information fields (zero-based offsets):

| Offset | Length | Meaning |
|---:|---:|---|
| 6 | 8 | Device family/name |
| 14 | 6 | PCB version |
| 34 | 8 | Serial field |

String decoding stops at NUL or 0xFF. PCB version V1.00 is represented internally as revision 100.

Position calibration consists of 577 LE16 words, including a final 0xFBCF marker. Amplitude calibration consists of 288 data words followed by 0xFACF. Invalid or unavailable amplitude calibration falls back to unity trim (0x0400). Factory position calibration is required for normal initialization.

The library does not write these persistent device areas. Host-side calibration CSV files are unrelated to USB EEPROM writes.

## 5. Bulk command reference

Notation: `LE16(x)`, `LE32(x)` and `LE48(x)` encode unsigned integers in 2, 4 and 6 bytes respectively.

| Command bytes | Purpose | Response |
|---|---|---|
| `0C 00` | Reset / FPGA version query | LE16 FPGA version |
| `06 00` | Acquisition state | LE16 state |
| `08 00 00 LE16(value) reg chip 00` | SPI register write | None |
| `0F 00 LE32(divisor-1)` | Timebase | None |
| `10 00 LE48(first) LE48(second)` | Horizontal timing | None |
| `11 00 00 slope 00 00` | Trigger edge | None |
| `12 00 ...` | Trigger source and ADC routing | None |
| `07 00 ...` | Trigger thresholds | None |
| `id 00 LE16(word)` | Channel vertical position | None |
| `1E 00 ...` | Amplitude trim | None |
| `03 00 01 00` | Start automatic acquisition | None |
| `03 00 00 00` | Start normal acquisition | None |
| `03 00 04 00` | Stop acquisition | None |
| `0D 00` | Buffer status | LE16 trigger address, LE16 end address |
| `0E 00 LE16(address)` | Set RAM read address | None |
| `05 00 LE16(words)` | Read RAM | Raw ADC bytes |

SPI chip selectors: shift registers = 0x01, PLL = 0x02, ADC = 0x04. Channel position command IDs for CH1 through CH4 are 0, 1, 2, 4 respectively. Command IDs are context-dependent; do not interpret every first byte as a globally unique opcode.

## 6. Hardware initialization

After protocol initialization, reset, device identification and factory calibration reads, the hardware initialization sequence writes these SPI registers:

| Chip | Register | Value | Delay after write |
|---|---|---|---:|
| ADC | 0x12 | 0x4777 | 2 ms |
| ADC | 0x33 | 0x0003 | 2 ms |
| PLL | 0x30 | 0x0065 | 2 ms |
| PLL | 0x0F | 0xF128 | 2 ms |
| PLL | 0x01 | 0x3812 | 15 ms |

These are empirically inherited settings, not a complete description of the ADC or PLL register maps.

## 7. Timebase and ADC modes

Timebase indices 0 through 35 represent the 1-2-5 sequence starting at 2 ns/div and ending at 1000 s/div. The divisor table used by command 0x0F is:

```
1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
2, 5, 10, 25, 50, 100, 250, 500, 1000,
2500, 5000, 10000, 25000, 50000, 100000,
250000, 500000, 1000000, 2500000, 5000000,
10000000, 25000000, 50000000, 100000000,
250000000, 500000000
```

The ADC mode is not necessarily the number of enabled channels.

| Enabled channels | Index 0-6 | Index 7 | Index 8-35 |
|---|---:|---:|---:|
| 1 | 1 | 2 | 4 |
| 2 | 2 | 2 | 4 |
| 3 or 4 | 4 | 4 | 4 |

For indices 0-7 the nominal sample interval is the ADC mode in ns. For later indices it is timebase ns/div divided by 250. These are software timing models; actual high-speed sampling frequency has not been independently verified.

## 8. Trigger configuration

Trigger source is a zero-based physical channel index and must refer to an enabled channel. Trigger level is an ADC code in the range 0-228, not a voltage.

Command 0x11 uses slope 0 for rising and 1 for falling. Command 0x07 is 26 bytes: opcode and zero byte, four groups of `[hi, hi, lo, lo]`, then eight copies of the requested level. Here hi = min(level+4,228), lo = max(level-4,0).

Command 0x12 is six bytes. Its routing fields depend on the channel mask, enabled count, timebase and ADC mode. The implementation in protocol.c is the normative reference for this bit packing; the fields are not fully independently decoded. Peak mode is disabled in the current configuration path.

Horizontal timing uses a requested pre-trigger sample count:

```
pre = floor(buffer_len * horizontal_percent / 100)
first = (latency + (pre + 100) * interval_ns) / 8
second = (buffer_len - pre + 8) * interval_ns / 8
```

Latency is 246 for FPGA versions 0xA000, 0xA00A and 0xA00B, otherwise 230. Both timing fields are rounded upward for intervals below 200 ns and downward otherwise, then encoded as LE48 in command 0x10. These are reference-derived timing formulas, not independently verified hardware timing equations.

The returned trigger sample index is based on the requested horizontal position. Actual edge placement can differ, especially at high sampling rates.

## 9. Vertical configuration

The hardware configuration layer selects ADC gain, ADC routing, timebase, horizontal timing, input relays, trigger routing, channel positions, trigger thresholds and amplitude trim. It repeats ADC register configuration after relay switching and includes settling delays (including 4 ms, 50 ms and per-channel position delays of 10 ms).

Factory position words are selected by physical channel, vertical range and ADC mode. The position command maps the user position 0-255 to a factory-calibrated hardware word. Intermediate ranges use reference-derived interpolation of factory endpoints. See calibration.c for exact indexing and rounding.

Amplitude command 0x1E is 26 bytes: opcode, zero byte, four LE16 trim values and four LE32 position-dependent corrections. Unity trim is 0x0400. Lane selection depends on ADC mode; it is not simply a list of enabled physical channels. See calibration.c for the exact mapping.

The host-side voltage conversion and runtime zero corrections do not change this wire protocol or factory calibration storage.

## 10. Acquisition transaction

```
START (auto or normal)
    |
    v
GET_STATE <--- delay 20 ms while not ready
    |
    | DATA_READY
    v
GET_BUFFER_STATUS
    |
    v
SET_READ_ADDRESS
    |
    v
READBACK command
    |
    v
Bulk IN until requested bytes received
```

State bits used by the library:

| Mask | Meaning |
|---|---|
| 0x0001 | Triggered |
| 0x0002 | Data ready |

Other bits are not decoded. Observed state values include 0xC402 (ready, untriggered) and 0xC403 (ready, triggered).

The acquisition buffer has 4096 sample positions per channel. For a triggered frame, the start address is calculated as:

```
start = (end_address - byte_count) & 0xFFF8
```

Arithmetic is reduced to a 16-bit address. For untriggered frames the read address is zero. The address formula follows the reference implementation; exact RAM and trigger address semantics remain partly reverse-engineered.

Readback encodes the byte count divided by two as LE16. The current helper requires a nonzero even byte count no greater than 65536. Partial reads are accumulated; zero-length or oversized responses are errors.

On a successful acquisition the implementation does not issue a separate STOP command.

## 11. Waveform layout

Samples are unsigned 8-bit ADC codes. The frame stride is independent of ADC mode:

| Enabled channels | Bytes per sample position | Total bytes |
|---|---:|---:|
| 1 | 1 | 4096 |
| 2 | 2 | 8192 |
| 3 or 4 | 4 | 16384 |

For stride 1 or 2, enabled channels are packed in ascending physical channel order. For stride 4, the byte offset is the physical channel index; disabled lanes are ignored.

Untriggered frames retain the complete raw byte buffer but expose only 4080 valid sample positions, skipping the first 16 potentially stale positions. Triggered frames expose all 4096 positions. The frame accessor accounts for the skip and stride.

Example: CH1 and CH3 enabled, stride 2:

```
CH1[0] CH3[0] CH1[1] CH3[1] ...
```

## 12. Failure handling

The acquisition readiness timeout uses a monotonic clock. It is not a hard deadline covering every USB transfer. On acquisition failure, STOP is attempted and the primary error is preserved.

A readiness timeout with successful STOP leaves the device CONFIGURED. Other acquisition failures, failed STOP, or partial hardware configuration failures require explicit recovery and put the device into ERROR. Recovery is close, open, reload host calibration if required, and configure.

Invalid arguments and insufficient caller buffers are rejected before starting hardware transactions. Runtime calibration commits only after all measurements and restoration of the original configuration succeed.

## 13. Validation and limitations

Hardware tests on the 6254BE verified repeated open/close, all 15 nonempty channel masks at the tested timebase, waveform acquisition, runtime zero calibration and persistence. The final waveform regression measured 53 ADC counts peak-to-peak at 100 mV/div, with a nominal 800 ns sample interval. With a x10 probe this corresponded to approximately 2.195 Vpp.

The final runtime zero calibration completed all 48 mode-4 channel/range combinations in 5.406 seconds. Persistence validation reported zero scaling discrepancy and RMS zero offset reduction from 3.795049 to 0.580549 ADC counts.

Not established: complete register meanings, full-speed USB behavior, compatibility across firmware variants, absolute gain accuracy, independently measured high-speed sample frequency, exact trigger positioning, continuous streaming, and persistent device write commands.

## 14. Implementation and references

Relevant implementation files:

- src/transport.h, src/transport_usb.c: transport contract and USB backend.
- src/protocol.h, src/protocol.c: framing and command encoding.
- src/hardware.c: hardware initialization and configuration order.
- src/config.c: channel modes and timebase calculations.
- src/calibration.c: factory calibration and hardware trim.
- src/acquisition.c: acquisition sequencing and waveform decoding.
- tests/test_protocol.c, tests/test_configure.c, tests/test_acquisition.c, tests/test_device.c: mock-based verification.

Reverse-engineering references used during development:

- https://github.com/pvachon/libhantek6xx4
- https://github.com/DKrepsky/hantek6xx4-lib

Retain applicable upstream license and attribution notices when distributing derived code.

This document is based on the recorded implementation history and hardware results, not a fresh audit of the latest local source tree. Where exact bit packing is not reproduced here, consult the corresponding implementation before changing the protocol.
