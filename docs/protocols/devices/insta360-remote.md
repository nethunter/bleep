# Insta360 GPS & Mini Remote BLE Protocol

Status: `Confirmed` (GPS Remote on X5; operator-approved on X3, X4, X4 Air); `Implemented candidate` (Mini Remote on X5 capture and X6 discovery/shutdown/`CAMERA OFF`/wake panel checks; X6 Start/Stop/status panel run open).  
Drivers & Source: `DriverId::Insta360` (`Insta360 GPS Remote`) & `DriverId::Insta360Mini` (`Insta360 Mini Remote`) over one shared runtime (`src/devices/insta360/{protocol,state,driver}.*`, `src/devices/camera_peripheral/gatt.cpp`).  
Tests & Lab: `test/cases/device_protocol_cases.inc`, `tools/insta360_lab/` ([README](../../../tools/insta360_lab/README.md)).

## 1. Provenance & Evidence

| Source | Scope | SHA-256 |
| --- | --- | --- |
| `x5_mini_control_gps_full.pcapng` | 32,711 pkts (2026-08-11); X5 + GPS Remote start/stop/mode/photo/off/wake | `898c24d3c7c1d3ce4a0b36669b032075e1e8799e399fa6b1e2af3fd000fe026e` |
| `PXL_20260811_213726419.mp4` | Synchronized X5 + GPS Remote video | `f961e7a0f1b62b0ec5d1b16accc72c796ef64cc82a292be299f93f99562921da` |
| `x5_mini_control.pcapng` | 45,275 pkts (2026-08-11); X5 + Mini Remote video/mode/photo | `388b7398e620e622dccbb01a17788f2592993507ea0f027c4043c4a511bede4f` |
| `x5_mini_control_on_off.pcapng` | 25,753 pkts (2026-08-11); X5 + Mini power off/on | `8546844db121b490943a623de5fd372336b4de08bcfc69e7671627fbcf819742` |
| `PXL_20260811_204251224.mp4` | Synchronized X5 + Mini Remote video | `1cadb78adfd7b6c97b2b0f5f5777a1e56ec2071b4ff66bb6efc926ac61a97859` |
| `identify.pcap` | 63,671 pkts (2026-09-04); X6 + Mini advertising | `11f7838b754f2ffca9eb471fbb53d87a18d531646def51463fae5f5921c265e4` |
| `x6-mini-channel37.pcap` | 4,224 pkts (2026-09-04); first followed X6 link & record actions | `40fba5154895a02079948ca3f79f99279905e37fbe49f57c27b083438d669c38` |
| `x6-mini-reconnect-3.pcap` | 3,686 pkts (2026-09-04); clean X6 reconnect, init, shutter, state | `7a219f7ce7969c51636ec04627f41a37c2eca01d989bf1c6222d78882851a7d1` |
| `PXL_20260904_182751452.jpg` | Third-party controller manual GPS/Mini model-assignment page | `a4cba64e143ee9d57d5d856b33b75bf0f4564b5be83cbd590f13dffa3ea096bd` |
| `insta360_lab` normal ADV nRF log | CoreBluetooth normal ADV accepted by X5 | `7d22ac385015671113e58b457e3e4f58be634d150836a0db943af188ecf07d0b` |
| `insta360_lab` negative ORBIT nRF log | Proved macOS CoreBluetooth suppressed ORBIT packet | `0e26af864063cf45f506923309bf3aa7eb4dd3afb2b51b5e7b5e41effa9d8496` |
| Public `pchwalek/insta360_ble_esp32` | MIT reference for Apple/ORBIT wake payload | Public reference |

## 2. BLE Role, Discovery & Mode Profiles

- **Role:** Camera is BLE Central; Ble(e)p is BLE Peripheral hosting service `0xCE80` (plus HID `0x1812` in shared `camera_peripheral/gatt.cpp`).
- **Two distinct driver identities:** advertising `0xCE80` on GPS mode makes X5 use legacy GPS display frames (`10 80`); advertising `Insta360 Mini Remote` + HID `0x1812` triggers Mini `0x55` frames.

| Profile | Advertised Name | ADV Payload | Scan Response |
| --- | --- | --- | --- |
| **GPS Remote** | `Insta360 Remote (Bleep)` | Flags `06` + Name (`28 B`) | Appearance `0x0180` + UUID `0xCE80` (`8 B`) |
| **Mini Remote** | `Insta360 Mini Remote` (exact required by X6; `Ble(e)p Remote` and `Insta360 Bleep Remote` failed X6 discovery) | Flags `06` + Appearance `0x0180` + Name (`29 B`) | UUID `0x1812` + TX `0 dBm` (`7 B`) |

### Accepted Camera Name Prefixes (`supportsRemoteProtocol`)

- **Shared (GPS & Mini):** `X3 `, `X4 `, `X4 Air `, `X5 `, `Ace Pro 2 `, `GO 3S `, `Insta360 GO 3S `
- **GPS only:** `ONE X2 `, `Ace Pro `, `Ace `, `ONE RS `, `ONE R `, `RS `, `ONE `, `GO 3 `, `Insta360 GO 3 `
- **Mini only:** `X6 `, `GO Ultra `, `Insta360 GO Ultra `

## 3. GATT Service Layout (`0xCE80`)

Declaration order **must** be `CE82` -> `CE81` -> `CE83` (X5 performs a profile walk before subscribing and sending state):
- `0000ce82-0000-1000-8000-00805f9b34fb`: Notify (remote -> camera)
- `0000ce81-0000-1000-8000-00805f9b34fb`: Write & Write Without Response (camera -> remote)
- `0000ce83-0000-1000-8000-00805f9b34fb`: Read (empty/unknown)

*(Physical remotes also expose opaque `0xF002` and `0xD0FF` services; the Mac `tools/insta360_lab/` harness proved a minimal `0xCE80`-only server receives full init and state.)*

## 4. Initialization, Shutter & Camera-State Vectors

No state-query command exists; after enabling `0xCE82` notifications, the camera
writes unsolicited init frames (including `FE EF FE 50 00 03 ...` and
`FE EF FE 07 00 06 <6B id>`) and then pushes capture state on `0xCE81`.
`decodeCaptureStatus()` handles both GPS (`10 80`) and Mini (`55 00 07`) frames,
validating `data[5] == len - 6` as the TLV payload length on variable-length
`10 80` text frames. When the camera connects with a generic display name
(`Insta360 GPS Remote` / `Insta360 Mini Remote`), Ble(e)p preserves the raw
advertised `<model> <6B serial>` in `bleName` for ORBIT wake and sets
`displayName` to the canonical model name (e.g. `Insta360 X5`).
On X5 in Mini mode, the camera does **not** send `0x55` frames while idle on
connect or mode switch; it emits `0x55` only on active capture transitions.

```text
GPS shutter toggle (CE82 notify):   FC EF FE 86 00 03 01 02 00
Mini shutter toggle (CE82 notify):  FC EF FE 86 00 03 01 00 00
Power off (CE82 notify, both):      FC EF FE 86 00 03 01 00 03
Power-off accepted (CE81 write):    FE EF FE 56 00 01 13   (Mini triggers local GAP disconnect)
```

| Profile | Frame on `0xCE81` | Decoded State | Confidence |
| --- | --- | --- | --- |
| GPS | `FE EF FE 10 80 <L> 01 XX 46 01 <digits/h/m>` (`L = len - 6`) | Video Idle (remaining time) | `Confirmed` |
| GPS | `FE EF FE 10 80 0D 01 XX 46 01 .HH:MM:SS` | Video Active (recording) | `Confirmed` |
| GPS | `FE EF FE 10 80 <L> 01 XX 46 01 " " <digits/+>` (`L = len - 6`) | Photo Idle | `Confirmed` |
| GPS | `FE EF FE 10 80 <L> 01 XX 2C 02 <digits>` (`L = len - 6`) | Photo Countdown (`Photo::Starting`) | `Confirmed` |
| GPS | `FE EF FE 02 80 05 01 28 51 <01\|02> 50` | Photo capture/save indicator (`Research`, not parsed) | `Research` |
| Mini | `FE EF FE 55 00 07 00 <00\|01\|02\|04> XX..XX` | Video: `00` Idle, `01` Starting, `02` Active (repeats), `04` Stopping | `Confirmed` (X5) / `Captured` (X6) |
| Mini | `FE EF FE 55 00 07 01 <00\|01\|02\|05> XX..XX` | Photo: `00` Idle, `01` Starting, `02` Active, `05` Saving | `Confirmed` (X5) |
| X6 Mini | `FE EF FE 63 00 0C <PP> 00 00 00 <TT:u32_le> 00 00 00 00` | Elapsed seconds (`PP=02` rec / `04` stop) — corroborative, not parsed | `Research` |

## 5. ORBIT Wake Beacon (`buildWakeAdvertisementData`)

After shutdown disconnect, Ble(e)p broadcasts for `60 s` using the 6-character
alphanumeric serial token (`SSSSSS`) from the paired camera name (e.g. `X5 1HDKAB`):

```text
ADV (31 B):  02 01 06 1B FF 4C 00 02 15 09 4F 52 42 49 54 09 FF 0F 00 <S0..S5> 00 00 00 00 E4 01
SCAN (3 B):  02 0A 00
```

Reconnect (not advertising API return) confirms wake.

## 6. State Truthfulness & Safety Rules

- Both shutter commands are **toggles**. On connection Ble(e)p sets a provisional video-idle state (`recordingConfirmed = false`) so immediate scene Start works; first `0xCE81` state frame replaces it. `RecordStop` is permitted only while confirmed recording; Photo mode exposes no capture trigger.
- Power-off is rejected while recording or photo capture is active. `... 01 00 00` without disconnect is **not** power-off.

## 7. Unresolved Fields & Hardware Gate

- Bytes 8–12 of `0x55`, purpose of `0xCE83`, opaque `0xF002`/`0xD0FF` services, and `0x50`/`0x58` (remaining capacity)/`0x52`/`0x5a` (mode)/`0x63` payload semantics remain `Unknown`/`Research`.
- **GPS Remote:** X3, X4, X4 Air, X5 operator-approved; X5 returning-wake address-routing fix awaits final recheck.
- **Mini Remote:** X6 exact-name discovery, shutdown, `CAMERA OFF`, and ORBIT wake panel-confirmed; X6 Start/Stop/status panel run and X5 Mini panel regression remain open.
