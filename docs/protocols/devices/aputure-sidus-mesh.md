# Aputure / amaran Sidus Mesh Protocol

Status: `Confirmed` (bounded PB-GATT, 7-step config, standards reachability, physical Ace 25c / MC Pro power & dedicated-group 5% RGB); `Research` (production unicast CCT/RGB readback, MT Pro UUID prefix discriminator, Pano 60c/120c).  
Driver & Source: `DriverId::AputureLight` (`src/devices/aputure_light/{protocol,crypto,runtime,driver,ble_match}.*`).  
Tests & Lab: `test/cases/mesh_light_cases.inc`, `tools/mesh_lab/{mesh_probe,decode_notifications}.py`.

See [../system/bluetooth-mesh-core.md](../system/bluetooth-mesh-core.md) for shared
PB-GATT (`0x1827`), Mesh Proxy (`0x1828`), AES-CMAC/CCM crypto, `AMSH` schema v3
storage, `SequenceAllocator`, and cross-brand proxy selection.

## 1. Provenance & Evidence

| Source | Scope | SHA-256 |
| --- | --- | --- |
| Private Sidus Link Android HCI log | Added & controlled Ace 25c + MC Pro over one retained MC Pro proxy (81 Data In writes, 34 Data Out notifications) | `342b8ebc77ee01c094f4bfbcfc8f5da16cf124430edb3049ef9a47499ebc0ce1` |
| Private `studio-lighter` capture corpus | Opcode `0x26` unicast power (`0x0001 -> 0x0002`), CCT, RGB, and node-reset vectors | Sanitized in `protocol.cpp` & `mesh_light_cases.inc` |
| Panel-owned Ace 25c + MC Pro + X60RGB lab runs (2026-08-07 / 2026-08-12) | Composition Data, segmented AppKey Add, cross-proxy fallback, optical three-light verify, MT Pro / Ray 60c checks | Recorded below |

## 2. BLE Role, Discovery & Pairing

- **Onboarding:** Ble(e)p scans `0x1827` (PB-GATT), deduplicates up to 4 candidates by `(address, addressType)`, auto-selects a single settled candidate after `750 ms` or shows a bounded picker for 2–4 candidates.
- **Steady-state reconnect:** tries the saved proxy address once, then scans for any saved member address or an authenticated Mesh Proxy Network ID (`0x1828`, type `0x00`, `k3(NetKey)`).
- **Proxy candidacy quirk:** Ace 25c stops advertising `0x1828` while physically Off, while MC Pro keeps advertising it and continues relaying authenticated statuses for both.

## 3. GATT & Configuration Sequence

Uses standard `0x1827` (`0x2ADB`/`0x2ADC`) and `0x1828` (`0x2ADD`/`0x2ADE`).
`runtime.cpp` executes **7 authenticated configuration steps** in order:

| Step | Opcode | Payload / Meaning | Notes |
| ---: | --- | --- | --- |
| 0 | `0x8008` | Config Composition Data Get (`page = 0`) | Segmented reply yields `CID`, `PID`, `VID`, elements, SIG & vendor models |
| 1 | `0x00` | Config AppKey Add (`NetKeyIdx=0, AppKeyIdx=0, AppKey`) | **Must** be segmented (20-byte payload -> two 12-byte segments); unsegmented fails with Invalid AppKey Index |
| 2 | `0x803D` | Config Model App Bind (vendor model) | MC Pro/MT Pro: `0x03F6:0x1000`; Ace/Pano: `0x0211:0x0000` |
| 3 | `0x801B` | Config Model Subscription Add (vendor -> common `0xC000`) | Reserved for explicit future group controls |
| 4 | `0x801B` | Config Model Subscription Add (vendor -> per-member `controlGroup`) | Per-member group (`0xC001`, `0xC002`, ...) |
| 5 | `0x803D` | Config Model App Bind (SIG Generic OnOff `0x1000`) | Used only for reachability/liveness |
| 6 | `0x801B` | Config Model Subscription Add (SIG `0x1000` -> `0xC000`) | — |

### Captured Composition Identities

| Model | CID / PID / VID | Replay / Features | Vendor Model | Mesh UUID Prefix (`Research`) |
| --- | --- | --- | --- | --- |
| Aputure MC Pro | `0x03F6` / `0x0000` / `0x0000` | 20 / `0x000F` | `0x03F6:0x1000` | `05010-` |
| Aputure MT Pro | `0x03F6` / `0x0000` / `0x0000` | 20 / `0x000F` | `0x03F6:0x1000` | `000F5-` (currently labels as MC Pro) |
| amaran Ace 25c | `0x0211` / `0x0000` / `0x3333` | 105 / `0x0007` | `0x0211:0x0000` | — |

*(If Composition Data omits a recognized vendor tuple, UI exposes explicit manual fixture identification for Ace 25c, Pano 60c, Pano 120c, and MC Pro.)*

## 4. Commands, Encodings & Golden Vectors

All vendor messages use 11-byte access payload `[0x26, checksum, tail[0..8]]`,
where `checksum = sum(tail[0..8]) & 0xFF`. Under ADR-041, Ble(e)p sends **all
ordinary per-fixture controls (`TurnOn`, `TurnOff`, `SetLightCct`, `SetLightRgb`,
and compound `Set*AndOn`) to `node->unicastAddress`**, never `0xC000`.

| Action | Access Payload / Formula | Confidence |
| --- | --- | --- |
| Power On | `26 8D 00 00 00 00 00 00 00 01 8C` | `Confirmed` |
| Power Off | `26 8C 00 00 00 00 00 00 00 00 8C` | `Confirmed` |
| Node Reset (unused in firmware) | `26 9D 00 00 00 00 00 00 00 00 9D` | `Research` |
| CCT (`2300..10000 K`, tint `-1000..1000`, bri `0..100`) | `tail = [0, 0, 0, 0, tintByte, cct_lo, cct_hi, briByte, 0x82]` where `cct = round(0x9F41 + (K - 5000)*8/5) - round(tint)`, `tintByte = round(0x40 - tint*0x40)`, `briByte = bri*250/100` | `Confirmed` (vector) / `Optimistic` (sweep) |
| RGB (`0xRRGGBB`, bri `0..100`) | `tail = [scaleLinear(bri,0x80), scaleLinear(bri,0x3E), 0, 0, scaleGamma(B,0xA0), scaleGamma(G,0x80)+scaleGamma(B,0x0F), scaleGamma(G,0x3E), scaleGamma(R,0xFA), 0x84]` (`pow(c/255, 0.75)`) | `Confirmed` (5% R/G) / `Optimistic` (sweep) |
| **WARNING: `0x0E` Group Power-On** | `26 0E 00 00 00 00 00 00 00 00 0E` — **NOT a read-only poll!** Turns emitters on and triggers 10-byte `0x26` status reply | `Confirmed` |

### Confirmed Reply & Probe Vectors

```text
0x26 power-on reply (MC Pro):  E8 00 00 00 00 20 A4 28 FA 02  (Off, bri=0xFA, id=02)
0x26 power-on reply (MC Pro):  E9 01 00 00 00 20 A4 28 FA 02  (On,  bri=0xFA, id=02)
0x26 power-on reply (Ace 25c): EB 00 00 00 00 80 56 1A FA 01  (Off, bri=0xFA, id=01)
0x26 power-on reply (Ace 25c): EC 01 00 00 00 80 56 1A FA 01  (On,  bri=0xFA, id=01)
Dedicated-group 5% Red (MC Pro -> C001):   26 87 06 03 00 00 00 00 00 FA 84
Dedicated-group 5% Green (Ace -> C002):    26 4B 06 03 00 00 00 80 3E 00 84
```

## 5. State Truthfulness, Quirks & Workarounds

- **Generic OnOff (`0x8201`/`0x8202`) is a shadow model:** confirmed on both MC Pro and Ace 25c — toggling OnOff changes model status without changing the physical emitter. Use only for node reachability/liveness, never emitter power.
- **No automatic polling:** `26 0E ... 0E` is prohibited from polling; per-fixture looks/power remain `Optimistic` until a safe read-only vendor Get is captured.
- **Compound look + On ordering & timing (`runtime.cpp`):** send Power On first, wait `100 ms`, then send the CCT/RGB payload last (a trailing Power On can revert RGB back to CCT).
- **`preserveOff` workaround:** changing CCT or RGB while `state.on == false` physically wakes Aputure lights; firmware sends a corrective `Power Off` `100 ms` later.
- **Replay protection:** redundant mesh relays forward duplicate source/sequence frames; receivers deduplicate per source address.

## 6. Unresolved Fields & Disproved Traps

- **Trap disproved:** `26 0E ... 0E` is a group power-on command, not a safe Get.
- **Trap disproved:** Composition Data alone cannot separate MC Pro from MT Pro (`0x03F6:0x1000` on both).
- **Unresolved:** bytes `1..6` of the `0x26` status reply; `0x0A` status payload fields; safe read-only vendor status query; Pano 60c/120c composition tuples.

## 7. Hardware Verification Gate

| Target | Confirmed | Open Gates |
| --- | --- | --- |
| Ace 25c / MC Pro | PB-GATT, 7-step config, cross-proxy relay, common-group power, dedicated-group 5% R/G | Production unicast 4-fixture isolation, full CCT/RGB sweeps, recovery/soak |
| MT Pro / Ray 60c | Operator-confirmed working via `Aputure Light` | Capture/UUID-prefix mapping (`MT Pro` currently displays as `MC Pro`), latency & endurance |
| Pano 60c / Pano 120c | Tuple mapped (`0x0211:0x0000`) | All hardware provisioning, control, and soak checks |
