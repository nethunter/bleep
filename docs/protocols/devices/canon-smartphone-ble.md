# Canon Smartphone-Mode BLE Protocol

Status: `Confirmed` (bounded BLE-only pairing, movie start/stop, state notifications, wake, and explicit power-off on EOS R6 Mark II & Mark III); `Blocked` (Wi-Fi/CCAPI handoff).  
Driver & Source: `DriverId::CanonBle` (`src/devices/canon_ble/{protocol,state,client,ble_match}.*`, `src/devices/canon_camera_name.h`).  
Tests: `test/cases/device_protocol_cases.inc`.

## 1. Provenance & Evidence

| Source | Scope | SHA-256 |
| --- | --- | --- |
| Public `3bl3gamer/canon-bluetooth-control` | EOS M6 service UUIDs, movie commands, `0x04` session ready | Public reference |
| Private EOS R6 Mark III discovery capture | Advertising `00010000-...`, scan response `EOSR6m3_...` + Canon mfr `0x01A9`, SMP Just Works bonding | `e61fbf83a0e57551fa64b086b06cf85772531d818aba41d1085afc842e0d0d62` |
| Minimized Android Camera Connect HCI capture (297 ATT pkts) | Confirmation-first pairing, `03`->`05` wake, `00 10`/`00 11` movie, `01 01 02`/`01 01 01` state | `fac58a7277072f25b45c91f5051dae9c335d71ca9323e9388b69f6e3399cd08c` |
| Minimized Camera Connect Wi-Fi handoff HCI capture (90 ATT pkts) | `00020004`/`00020006` reads, `04` leave shooting, `00020002`=`01` AP start, `05` power down | `25e59aca42f47a9ca554fd85273f8bfe5b9f5577d96c9d59051838e407bf17ad` |

## 2. BLE Role, Discovery & Pairing

- **Role:** Ble(e)p is BLE Central; camera is BLE Peripheral (operator must use **Connect to smartphone → Add a device to connect to** for initial pairing).
- **Discovery (`ble_match.h`):** accepts primary service `00010000-0000-1000-0000-d8492fffa821`, Canon manufacturer data `0x01A9`, or local name containing `EOS`, `R6`, or `PowerShot` (handles split ADV/SCAN_RSP). Excludes already-saved/bonded Canon bodies when adding another camera. In `0x01A9` 6-byte manufacturer payloads (`01 23 33 ...`), `01 23 33 00 00 02` indicates open pairing mode (prioritized in candidate scoring), while `01 23 33 <id0..1> 02/01` indicates a paired body awake (`02`) or powered off (`01`).
- **Bonding & recovery:** legacy Just Works SMP bonding (Android requests SC+MITM, camera accepts bonding only). Two consecutive encryption failures delete the local stale bond and return to discovery; one failed direct reconnect falls back to scanning. All GATT writes use Write With Response (`0x12`), matching Camera Connect.

## 3. GATT Services & Characteristics (`...-0000-1000-0000-d8492fffa821`)

| Service | Characteristic | Purpose |
| --- | --- | --- |
| `00010000` (Pairing) | `00010006` | Pairing command (Write) / confirmation indications (`02` ok, `03` rejected) |
| `00010000` (Pairing) | `0001000a` | Pairing data (`03`+16B ID, `04`+name, `05 02` Android, `01` finish, post-pair `06`/`07`/`08`/`0c`) |
| `00010000` (Pairing) | `0001000c` | Post-pair structured indications (present on R6 III; **absent on R6 II**) |
| `00020000` (Wi-Fi handoff, unused) | `00020002` / `0002`+`3`/`4`/`6` | AP start (`01`), status (`01 03` / `02 03`), SSID, 8-byte credential |
| `00030000` (Shooting) | `00030010` / `00030011` | Mode command (`03` wake, `04` exit shooting, `05` power off) / result notify |
| `00030000` (Shooting) | `00030030` / `00030031` | Movie control (`00 10` start, `00 11` stop) / state read+notify |

## 4. Initialization & Power Lifecycle

1. Connect & encrypt/bond via SMP.
2. **First pairing (confirmation-first):** write `[0x01, <name>]` to `00010006`, subscribe to indications, wait for `02` (`03` = rejected). Write `[0x03, <16B controller ID>]`, `[0x04, <name>]`, `[0x05, 0x02]`, and `[0x01]` to `0001000a`.
3. **Optional post-pair queries (R6 III when `0001000c` exists):** write `06`, `07`, `08`, `0c` to `0001000a` and validate `0001000c` first-byte tags (`0x06->0x01`, `0x07->0x02`, `0x08->0x03`, `0x0c->0x07`). `0x06` (`01` + chunk 1) and `0x07` (`02` + NUL-terminated chunk 2) carry the camera's full ASCII model name (`Confirmed`, used to auto-name generic `Canon (Smart)` records while preserving `bleName`); skipped on R6 II (which falls back to `canonicalDisplayName()`).
4. **Wake & enter BLE shooting:** subscribe to `00030011` & `00030031`, write `03` to `00030010`, wait for `0x04` (R6 II/M6) or `0x05` (R6 III) (`SessionReady`).
5. **Initial state read:** read `00030031` once after `SessionReady` to seed idle/recording.
6. **Explicit power-off (`05`):** write `05` to `00030010` -> camera returns `01` on `00030011` and disconnects (~150 ms later). Reopening/preparing reconnects and sends `03` to wake.

## 5. Commands, Notifications & Golden Vectors

```text
Movie start (00030030):        00 10
Movie stop  (00030030):        00 11
Recording started (00030031):  01 01 02
Recording stopped (00030031):  01 01 01
Button/focus noise (00030031): 10 10 10   (ignored; not recording state)
```

## 6. State Truthfulness & Safety Rules

- Capture proved an initial `00 10` can receive `01 01 01` + `03 12` without starting recording: ATT write success never confirms recording.
- State changes **only** on exact `01 01 02` (Recording) or `01 01 01` (Stopped) notifications; `10 10 10` and unknown payloads are ignored.
- Ble(e)p never writes `00020002` (`01`) and never joins camera Wi-Fi in this BLE-only driver.

## 7. Unresolved / Blocked Scope

- Exact semantics of post-pair capability payloads (`08`/`0c` on `0001000c`) remain `Research` (`06`/`07` are `Confirmed` as the two-chunk camera model name).
- Wi-Fi DHCP, HTTP endpoint, and CCAPI commands after `00020002` handoff remain `Blocked` (no Wi-Fi capture).

## 8. Hardware Verification Gate

| Check | Status |
| --- | --- |
| EOS R6 Mark II & Mark III: pair, wake, start/stop, camera-reported state | **Confirmed** |
| Forget/re-pair, multi-camera coexistence, and EOS R6 (original) | **Open** |
