# Canon BR-E1 Trigger BLE Protocol

Status: `Confirmed` (hardware-verified stateless movie-record trigger on EOS R6 Mark II/III).  
Driver & Source: `DriverId::CanonTrigger` (`src/devices/canon_trigger/{protocol,state,client,ble_match}.*`).  
Tests: `test/cases/device_protocol_cases.inc`.

## 1. Provenance & Evidence

Derived from public Canon BR-E1 remote protocol documentation and verified on
Ble(e)p hardware against Canon EOS R6 Mark II and EOS R6 Mark III.

## 2. BLE Role, Discovery & Pairing

- **Role:** Ble(e)p is BLE Central with SMP bonding; the Canon body is BLE Peripheral when placed in its Bluetooth remote / BR-E1 pairing menu.
- **Discovery (`ble_match.h`):** advertises primary service `00050000-0000-1000-0000-d8492fffa821`.
- **Identity:** BR-E1 pairing is distinct from Canon Camera Connect smartphone pairing (`Canon (Smart)`). Ble(e)p filters out already-saved/bonded Canon bodies during Add Device and maps `EOSR6m2_...` / `EOSR6m3_...` to canonical model names (`canon_camera_name.h`).

## 3. GATT Service & Characteristics

| Purpose | UUID | Direction |
| --- | --- | --- |
| Primary Service | `00050000-0000-1000-0000-d8492fffa821` | — |
| Pairing Name | `00050002-0000-1000-0000-d8492fffa821` | Write |
| Shutter / Control | `00050003-0000-1000-0000-d8492fffa821` | Write |

## 4. Initialization & Trigger Sequence

1. Bond over SMP.
2. On first pairing, write `[0x03, <controller_name_ascii...>]` (max `41` bytes total, prefix `kPairingNamePrefix = 0x03`) to `00050002-...`.
3. To trigger movie recording (`RecordTrigger`):
   - Write `[0x88]` (`kMovieMode 0x08 | kShutterButton 0x80`) to `00050003-...`.
   - Hold `200 ms` (`kTriggerHoldMs = 200`).
   - Write `[0x08]` (`kRecordTriggerRelease`) to `00050003-...`.

## 5. Golden Vectors (`test_canon_trigger_pairing_name_and_trigger_bytes`)

```text
Pairing name ("Studio Panel"): 03 53 74 75 64 69 6f 20 50 61 6e 65 6c
Movie trigger press:           88
Movie trigger release:         08
```

## 6. State Truthfulness & Safety Rules

- **Stateless toggle only:** BR-E1 provides **no** recording-state readback or notification. `Canon (Trigger)` exposes `RecordTrigger` only (never `RecordStart`/`RecordStop`); generated Stop in scenes repeats `RecordTrigger`.
- Physical camera mode (Movie vs Stills, remote enable) determines how the camera acts on `0x88`/`0x08`.

## 7. Hardware Verification Gate

| Model | Status |
| --- | --- |
| EOS R6 Mark II / Mark III | **Confirmed** (pair, reconnect, stateless movie trigger) |
