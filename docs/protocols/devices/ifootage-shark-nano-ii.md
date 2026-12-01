# iFootage Shark Nano II BLE Protocol

Status: `Confirmed` (hardware-verified panel control for keypoints, timing, route config, manual motion, and run progress).  
Driver & Source: `DriverId::SharkNanoII` (`src/devices/shark_nano_ii/{protocol,state,client,ble_match}.*`).  
Tests: `test/cases/device_protocol_cases.inc`.

## 1. Provenance & Evidence

Ported from the original Shark Nano II reverse-engineering notes and verified
with golden-vector unit tests and physical iFootage Shark Nano II hardware runs.
Confidence labels follow [../README.md](../README.md).

## 2. BLE Role, Discovery & Pairing

- **Role:** Ble(e)p is BLE Central (`SecurityPolicy::None`, no SMP bonding); the slider is BLE Peripheral.
- **Discovery (`ble_match.h`):** matches primary service `0xFFF0` or advertised name containing `"Nano"` or `"Shark"`.
- **Reconnect:** saved target address/type connects directly (`3000 ms` timeout/watchdog).

## 3. GATT Service & Wire Framing

- **Service:** `0xFFF0`
- **Write characteristic:** `0xFFF2` (request-response handshake/commands)
- **Notify characteristic:** `0xFFF1` (streamed notifications; copied to `1024`-byte FreeRTOS stream buffer in NimBLE callback and parsed in `loop()`)

### Frame Envelope (`kMaxFrame = 96`)

```text
AA BB <family:u8> <code:u8> <len:u16_be> <data[len]> <crc32_be(body)> BB AA
```

- `body` = `<family> <code> <len_hi> <len_lo> <data[len]>`.
- CRC is standard IEEE/zlib CRC-32 (`0xEDB88320`, init/final `0xFFFFFFFF`) computed over `body` only.
- `FrameScanner` (`kBufCap = 512`) handles arbitrary BLE fragmentation, trailing `0xAA` prefixes across notifications, and resynchronizes on CRC/suffix mismatch.

## 4. Initialization & Session Lifecycle

On connect (`SharkClient::sendHandshake()`):
1. Subscribe to `0xFFF1` notifications.
2. Write `06 18 0001 02` (session enable; slider begins pushing state).
3. Write `buildControlPing(0x15, tx)`.
4. Write `buildControlPing(0x00, tx)` (request 41-byte status snapshot).
5. Write `buildControlPing(0x03, tx)` (request keypoint presence bitmap).
6. Write `buildTimingQuery(tx)` (`06 08 0001 <tx>`, request 29-byte timing table).

## 5. Commands, State & Golden Vectors

| Direction | Family / Code | Length | Meaning & Fields | Confidence |
| --- | --- | ---: | --- | --- |
| App -> Slider | `06 18` | 1 | `[0x02]` handshake enable | `Confirmed` |
| App -> Slider | `06 00` / `03` / `08` / `15` | 1 | `[tx]` snapshot / presence / timing / ping query | `Confirmed` |
| App -> Slider | `03 02` | 2 | `[tx, flag]` manual tracking (`0x00` enable, `0x01` disable) | `Confirmed` (`0x01`) / `Research` (`0x00`) |
| App -> Slider | `03 03` | 9 | `[tx, slot_A..slot_H]` keypoint markers: `0x00` delete, `0x01` set, `0x02` idle, `0x03` go | `Confirmed` |
| App -> Slider | `03 04` | 7 | `[tx, slide:i8, pan:i8, 0,0,0,0]` manual velocity, clamped to `[-100, 100]` | `Confirmed` |
| App -> Slider | `03 05` | 10 | `[tx, s0..s8]` route config (`0xFF` = unchanged): `s1` loop (`0`/`1`), `s2` direction (`0` fwd, `1` rev) | `Confirmed` |
| App -> Slider | `03 08` | 29 | `[tx, 7 x 4B tuples]` timing write (B..H; byte2 = speed %, byte3 = hold s) | `Confirmed` |
| App -> Slider | `03 0D` | 3 | `[tx, 0x00, state]` run state: `0x00` Stop, `0x03` Standby, `0x04` Start | `Confirmed` |
| Slider -> App | `06 00` | 41 (`0x0029`) | Status snapshot: `data[2]` = battery % (`<= 100`) | `Confirmed` |
| Slider -> App | `06 03` | `>= 2` | Keypoint presence: `data[1..8]` non-zero = slot A..H present | `Confirmed` |
| Slider -> App | `06 08` / `03 08` | 29 (`0x001d`) | Timing table: `[tx] + 7 x 4B` for B..H (`+2` speed %, `+3` hold s); slot A has no inbound segment | `Confirmed` |
| Slider -> App | `16 10` | 19 (`0x0013`) | Run progress: `d[0]` seq, `d[2]` state (`0x00`/`0x03`/`0x04`/`0x06` preview), `d[3]` segment, `d[4]` stage, `d[5..6]` units `0..1000` (`units/10` %), `d[10]` stepIndex | `Confirmed` |

### Golden Vector (`buildControlPing(0x15, 0x42)`)

```text
AA BB 06 15 00 01 42 AF 6C B4 ED BB AA
```

## 6. State Truthfulness & Safety Rules

- `reduceFrame()` updates battery, keypoint presence, timing table, and run progress strictly from validated slider frames.
- **Cascade keypoint delete:** deleting slot `i` (`buildKeypointDelete`) also marks every later present slot `j > i` with `0x00` to match firmware/slider route semantics.
- **Timing edits:** `patchTimingTable()` performs a read-modify-write over the last slider-reported 29-byte `08 001d` table and rejects slot A (`0`).
- **Physical safety:** motion and run commands move real hardware; ACK/write completion is never treated as arrival or completion without `16 10` progress notifications.

## 7. Unresolved Fields & Open Gates

- `06 00` bytes other than battery (`data[2]`) and `16 10` bytes outside sequence/state/segment/stage/units/stepIndex remain unmapped.
- Manual tracking enable (`03 02 ... 00`) is inferred from confirmed disable (`01`).

## 8. Hardware Verification Gate

| Check | Status |
| --- | --- |
| Discovery, connect, battery, keypoints A–H, set/go/delete, timing, direction, loop, joystick, Start/Standby/Stop | **Confirmed** |
