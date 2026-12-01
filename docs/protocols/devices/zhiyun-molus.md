# Zhiyun MOLUS (X100 / X60RGB) Protocol

Status: `Experimental` (single- and dual-fixture shared-gateway CCT, RGB, power, and scene control bench-verified on panel; same-model multi-fixture selector allocation and multi-hour soak open).  
Driver & Source: `DriverId::ZhiyunLight` (`src/devices/zhiyun_light/{protocol,state,client,driver,ble_match}.*`).  
Tests & Lab: `test/cases/mesh_light_cases.inc`, `tools/mesh_lab/{zhiyun_probe,decode_zhiyun_capture}.py`.

See [../system/bluetooth-mesh-core.md](../system/bluetooth-mesh-core.md) for shared
PB-GATT (`0x1827`), `AMSH` schema v3 persistence, and cross-brand Mesh Proxy
bearer selection.

## 1. Provenance & Evidence

| Source | Scope | SHA-256 |
| --- | --- | --- |
| ZY Vega Android HCI log (X100) | Single-fixture add & control (`pl105`, FW `1.8.4`) | `2d677dac86f0896026add3ba1d41910ca663819291f50dd30491379caa6bab1f` |
| ZY Vega Android HCI log (X60RGB) | Single-fixture add & RGB/CCT/power control (`plx104`, FW `1.7.0`) | `052ee361c6223db63951045c6318fb2a3a011176472cee76116e4d2f830dec12` |
| ZY Vega Android HCI log (X100 + X60RGB #1) | 201 `0xFEE9` writes through retained X100 gateway | `d61d04de34eec7d8dabc5d8284cf0e3ec3431299fbec0d58f3fc7a8c8af47430` |
| ZY Vega Android HCI log (X100 + X60RGB #2, 2026-09-03) | Proved shared routing (`00 80` = X60RGB, `01 80` = X100) & read-back confirmation | `418da13b712fa8141fc0309f9c731497c24f1ef74770fd89e2fed45f67de0b4b` |

## 2. BLE Role, Discovery & Gateway Routing

- **Discovery (`ble_match.h`):**
  - X100: name prefix `PL105_`, company `0x0905`, mfr data `pl105\0`.
  - X60RGB: name prefix `X104_`, company `0x0905`, mfr data `plx104`.
  - Factory-reset fixtures advertise `0x1827` (PB-GATT); provisioned fixtures advertise `0x1828` (Mesh Proxy) + `0xFEE9`. Note: X100 Capabilities PDU sets Static-OOB available, but No-OOB (`0`) succeeds.
- **Onboarding:** bounded picker (`<= 4` candidates, 750 ms auto-select for 1). After PB-GATT, firmware auto-rediscovers `0x1828`, verifies `0xFEE9` identity, and persists `routingSelector` in `AMSH` schema v3 before closing provisioning.
- **Shared gateway (`BleSlotKey {DriverId::PanelOwnedMesh, 1}`):** one retained BLE link to a single Zhiyun gateway carries both standard `0x1828` Mesh traffic (for Aputure/amaran members) and cleartext `0xFEE9` control frames for **all** Zhiyun members, routed by each member's persisted 1-byte `routingSelector` (`sel`). Logical members initialize serially with a `300 ms` quiet interval.

## 3. GATT & Wire Framing

| Role | UUID | Properties |
| --- | --- | --- |
| Proprietary Service | `0xFEE9` | Primary |
| App -> Light | `d44bc439-abfd-45a2-b575-925416129600` | Write / Write Without Response |
| Light -> App | `d44bc439-abfd-45a2-b575-925416129601` | Notify |

### Envelope (`kMaxFrameSize = 80`)

```text
24 3c | len:u16_le | dir:2B (00 01 req / 01 00 rsp) | seq:u16_le | cmd:u16_le | payload[n] | crc16_xmodem_le(body)
```

- `body` = `dir .. payload` (`len` bytes). Total frame size = `len + 6`.
- Replies echo `seq` and `cmd`. CRC-16/XMODEM example: `24 3c 06 00 00 01 02 00 03 20 08 36` (`CRC = 0x3608`).

## 4. Initialization Sequence

Runs sequentially per logical member starting at `seq = 2` (`client.cpp:391-430`):
1. `0x2003` (empty payload) -> physical gateway identity (`pl105` / `plx104`; used directly during onboarding, accepted from either gateway in shared mode).
2. `0x8001` (empty) -> firmware string (e.g. `1.8.4`, `1.7.0`).
3. `0x2001` (empty) -> status.
4. `0x0006` with payload `{selector, 0x80, 0x00, 0x00}` (mode read).
5. State reads (using `{selector, 0x80, 0x00, ...}`):
   - **X100:** `0x1001` (bri), `0x1002` (CCT), `0x1008` (power).
   - **X60RGB:** `0x1002` (CCT), `0x1008` (power), `0x1001` (bri).

## 5. Commands, State & Golden Vectors

Payload prefix: `<sel> 80 00` for read request/reply; `<sel> 80 01` for write/echo.
All multi-byte values are little-endian.

| Cmd | Data Type | Range / Step | Models | Confidence |
| --- | --- | --- | --- | --- |
| `0x1001` | `float32_le` | `0..100` % (whole % written; supply-clamped) | X100, X60RGB | `Confirmed` |
| `0x1002` | `uint16_le` | `2700..6500` K (snapped to `100 K` steps) | X100, X60RGB | `Confirmed` |
| `0x1004` | `float32_le` | `0..300` deg (`RGB -> HSI`; red 0, orange 30, green 120, cyan 180, blue 240, magenta 300) | X60RGB | `Confirmed` |
| `0x1005` | `float32_le` | `0..100` % saturation | X60RGB | `Confirmed` |
| `0x1008` | `uint8` | `0x00` Off / `0x01` On | X100, X60RGB | `Confirmed` |

### Golden Vectors (Captured)

```text
X100 (sel=00) write brightness 51.0%, seq 0x00d9: 24 3c 0d 00 00 01 d9 00 01 10 00 80 01 00 00 4c 42 31 69
X100 (sel=00) write CCT 5600 K,      seq 0x016b: 24 3c 0b 00 00 01 6b 01 02 10 00 80 01 e0 15 41 16
X100 (sel=00) write power Off,       seq 0x0172: 24 3c 0a 00 00 01 72 01 08 10 00 80 01 00 9b 6d
X100 (sel=00) read reply bri 3.0%,   seq 0x0006: 24 3c 0d 00 01 00 06 00 01 10 00 80 00 00 00 40 40 28 f3
X100 (sel=00) read reply CCT 5600 K, seq 0x0007: 24 3c 0b 00 01 00 07 00 02 10 00 80 00 e0 15 9b 9c
X100 (sel=00) read reply power On,   seq 0x0008: 24 3c 0a 00 01 00 08 00 08 10 00 80 00 01 fc 53
X60  (sel=01) write CCT 5100 K,      seq 0x000b: 24 3c 0b 00 00 01 0b 00 02 10 01 80 01 ec 13 4d 26
X60  (sel=01) write hue 240 deg,     seq 0x013b: 24 3c 0d 00 00 01 3b 01 04 10 01 80 01 00 00 70 43 b6 5e
X60  (sel=01) write power Off,       seq 0x020b: 24 3c 0a 00 00 01 0b 02 08 10 01 80 01 00 a8 2a
```

## 6. State Truthfulness & Quirks

- **Read-back confirmation only:** firmware ignores setter echoes (`sel 80 01`) and confirms **every** field (power, brightness, CCT, hue, saturation) by issuing an explicit read (`sel 80 00`) on the member's `routingSelector` and verifying the reply matches.
- **Sequential writes:** back-to-back writes can drop the first parameter; firmware writes and confirms each parameter sequentially (brightness -> CCT, or hue -> saturation -> brightness).
- **100 K quantization & brightness flooring:** fixtures snap CCT to `100 K` and floor fractional brightness; Ble(e)p snaps CCT targets before writing and writes whole-percent brightness.
- **Supply-dependent ceiling:** on under-powered USB-C (e.g., 60 W), fixtures clamp brightness (e.g., 60% on X100, 80% on X60RGB) and report the clamped value on read-back; two matching clamped read-backs record `LIMIT XX%`.
- **Pre-staging color while Off:** X60RGB applies hue/saturation while powered off, so looks can stage before `TurnOn`.

## 7. Unresolved Fields & Disproved Traps

- **Trap disproved:** `routingSelector` is **not** model-derived and **not** equal to standards-mesh unicast (`0x00` vs `0x01` flipped across captures; earlier shared-routing failure was caused by a hardcoded `selector = 1` bug in reply matching).
- **Unresolved:** `0x1201` (polled ~8 s, reply `00 80 65`), `0x1202`, `0x1101`, `0x2005` pre-provision notify, effect modes, current-mode readback, and whether ordinal selector assignment holds across two same-model fixtures.

## 8. Hardware Verification Gate

| Check | Status |
| --- | --- |
| X100 & X60RGB onboarding, power/CCT/RGB/brightness read-back, shared gateway + Desk scene | **Bench-verified** |
| Second same-model fixture selector allocation, non-gateway power-loss / gateway fallback, multi-device soak | **Open** |
