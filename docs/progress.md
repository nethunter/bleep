# Project Progress

Live status, verified build/test measurements, open hardware gates, and the
latest session summaries. Per [AGENTS.md](../AGENTS.md), keep at most the
latest 5 session entries here; complete historical logs live in Git history.

## Current Baseline

- **Firmware version:** `0.4.0` (`custom_firmware_version` in [platformio.ini](../platformio.ini))
- **Git base:** `main` (`0.4.0` stable release preparation on `wip/stable-0.4.0`)
- **Target hardware:** CrowPanel 1.28" ESP32-C3 (`bleep` on `ota_0`, fixed `bleep_recovery` via `partitions/bleep_recovery.csv`)

## Latest Verified Build, Test & Memory Snapshot

| Check / Environment | Result | Notes & Measurements |
| --- | --- | --- |
| `platformio test -e native` | **PASSED (128/128)** | Protocol, mesh, registry, scene, Wi-Fi arbiter, BLE, BM8563 RTC, screen auto-off, reset diagnostics, default light look cache |
| `platformio run -e ui_sim` + `.pio/build/ui_sim/program` | **PASSED** | Full 240x240 screenshot traversal + camera wake, look-default & chip REC-badge regressions; 64 KiB LVGL heap (`45,560 B` free, `31%` used, `13,179 B` peak) |
| `tools/run_protocol_labs.py` | **PASSED (10/10)** | `gopro_lab` `5/5`, `insta360_lab` `5/5` |
| `scripts/test_firmware_update_tools.py` | **PASSED (7/7)** | Signed manifest, rollback, and layout checks |
| `scripts/check_repository_artifacts.py` | **PASSED** | Zero forbidden artifacts or private host paths (`435` tracked files); synced manual PDF SHA-256 `8675ec85...` |
| `platformio run -e bleep` | **PASSED** | ESP32-C3 (`44.6%` RAM: `146,068 B` / `327,680 B`; `71.6%` flash: `2,110,514 B` / `2,949,120 B`) |
| `platformio run -e bleep_recovery` | **PASSED** | ESP32-C3 (`12.7%` RAM: `41,564 B` / `327,680 B`; `87.9%` flash: `922,016 B` / `1,048,576 B`) |
| `scripts/check_ota_layout.py` | **PASSED** | Firmware `2,269,888 B` (ceiling `0x2C0000`), recovery `940,880 B` (ceiling `0xF0000`) |
| `platformio run -e bleep -t upload` | **Pending on `main`** | Flashed `5cd1bd2` (`2,269,888 B` to `ota_0`); re-flashing `0.4.0` after `--no-ff` merge onto `main` |

## Open Hardware Verification Gates

See [Device support](device-support.md) and each spec under `docs/protocols/devices/` for exact-model boundaries.

| Device / Subsystem | Open Gate | Reference |
| --- | --- | --- |
| Aputure Sidus Mesh | 4-fixture unicast isolation, Pano 60c/120c telemetry, UUID-prefix MT/MC Pro split, 10-min/100-cmd soak | [aputure-sidus-mesh.md](protocols/devices/aputure-sidus-mesh.md) |
| Zhiyun MOLUS Mesh | 2nd same-model selector allocation (`X100` / `X60RGB`), non-gateway drop & fallback, soak | [zhiyun-molus.md](protocols/devices/zhiyun-molus.md) |
| Canon Smartphone BLE | Forget/re-pair cycle and multi-device coexistence on EOS R6 Mark II/III; Wi-Fi/CCAPI Blocked | [canon-smartphone-ble.md](protocols/devices/canon-smartphone-ble.md) |
| GoPro Open GoPro | Camera-button recording state sync, forget/re-pair, multi-GoPro, coexistence, non-MAX2 models | [gopro-open-gopro.md](protocols/devices/gopro-open-gopro.md) |
| Insta360 GPS / Mini Remote | GPS X5 returning wake route recheck & GO 3; Mini X6 Start/Stop + status run; X5 Mini & GO Ultra | [insta360-remote.md](protocols/devices/insta360-remote.md) |
| DJI Osmo | Reconnect after Sleep/power-off, forget/re-pair, coexistence on Action 5 Pro & Osmo 360 | [dji-osmo.md](protocols/devices/dji-osmo.md) |
| Phone Camera HID | Non-Pixel phones (iPhone, Samsung Galaxy, OnePlus, Xiaomi/Redmi) and multi-phone coexistence | [phone-camera-hid.md](protocols/devices/phone-camera-hid.md) |
| Sony Camera (`RMT-P1BT`) | Full BLE capture still required (placeholder `CAPTURE REQUIRED` record only) | [sony-rmt-p1bt.md](protocols/devices/sony-rmt-p1bt.md) |
| Tascam Portacapture X8 | Battery/media/mixer telemetry fields and untested sibling Portacapture models | [tascam-portacapture-x8.md](protocols/devices/tascam-portacapture-x8.md) |
| Home Assistant Local | All 6 supported domains end-to-end, HTTP/WS auth recovery, 10-cycle teardown heap soak | [home-assistant-local.md](protocols/devices/home-assistant-local.md) |
| Multi-Ble(e)p Manufacturing | Shared-room coexistence & multi-unit factory QA sign-off | [multi-bleep-manufacturing.md](multi-bleep-manufacturing.md) |

## Next Safe Task

- Exercise the high-stakes shoot hardening changes (multi-device parallel scenes, best-effort Stop, Cut Guard, tally ring/haptics, Portal Pre-Flight/Backup, BM8563 RTC, and I2C/TWDT resilience) on hardware, and run CI to verify `bleep_roboto` and isolated driver profiles.

## Recent Sessions

### Stable Release `0.4.0` (`0.3.6`..`0.4.0`)

- **Release scope & version rationale:** Audited `0.3.6` (`f72a9df`) to `5cd1bd2` and bumped `custom_firmware_version` to `0.4.0` (backwards-compatible minor release covering Insta360 GPS/Mini Remote split & auto-naming, camera wake from trigger, remembered sequence light looks, recording chip corner REC badges, scene duplication & parallel waves, high-stakes shoot hardening, and Portal Pre-Flight/Backup). Synchronized [device-support.md](device-support.md) (`0.4.0`, `12` logical active instances).
- **Manuals & UI figures (`docs/manual/`, `hardware/packaging/`, `website/downloads/`):** Audited since `23d70f8`, refreshed `ui-home.png` (`Quick Roll`), `ui-scene-ready.png`, and `ui-settings.png`, rewrote changed sections in [manual.md](manual/manual.md) with Humanizer style (catching the outdated Home `Groups` caption), rebuilt `bleep-instruction-manual.pdf` (24 pages, synced to `website/downloads/` with identical SHA-256 `8675ec85c9fac668618b981d98fa9c0237c059fe32049d14e7115f502e5d7a92`), and regenerated `bleep-pocket-guide-2up.pdf` (Panels 4, 6, 7, 11). Rendered all pages via Swift/PDFKit (`120 DPI` manual contact sheets + full-res pages 1, 2, 3, 4, 5, 6, 7, 8, 9, 13, 14, 15, 16, 17, 18, 21, 24; `150 DPI` duplex pocket guide pages 1–2) with zero layout or clipping defects.
- **Verification & open gates:** `native` (`128/128`), `run_protocol_labs.py` (`10/10`), `test_firmware_update_tools.py` (`7/7`), `check_repository_artifacts.py` (`435` tracked files), `ui_sim` (`45,560 B` free LVGL heap), `bleep_recovery` (`41,564 B` RAM / `922,016 B` flash), `bleep` (`146,068 B` RAM / `2,110,514 B` flash), and `check_ota_layout.py` all passed; hardware verification gates in the table above remain open for untested models/soaks.

### Camera Power-On From Trigger Button (`camera_trigger_power_on`)

- **Wake-on-trigger (`src/devices/canon_ble/ui.cpp`, `src/devices/gopro/ui.cpp`, `src/devices/insta360/ui.cpp`):** Routed both the physical Action Button short press and the primary on-screen trigger button to enqueue `CameraPowerOn` (without auto-recording) when a wakeable camera is powered off or asleep, presenting an enabled `"TURN ON"` (or `"RETRY"` after a failed Insta360 wake) control while keeping unpaired Insta360 onboarding non-wakeable.
- **Distinct power-on styling (`src/ui/recorder_shell.*`):** Added `recorder_shell::ActionStyle::PowerOn` with a cyan ring (`0x35C7F2`), dark fill (`0x132A3A`), and `LV_SYMBOL_POWER` icon on Montserrat builds so the wake control is visually distinct from the record button.
- **Verification:** Merged alongside `default_light_look_sequence`; `native` (`128/128`), `ui_sim` (`45,552 B` free LVGL heap with physical & on-screen wake checks), `scripts/check_repository_artifacts.py`, `bleep` (`146,020 B` RAM / `2,110,250 B` flash), and USB flash upload to `/dev/cu.usbserial-211240` all passed.

### Default Sequence Light Look From Device Screen (`default_light_look_sequence`)

- **Core look cache (`src/core/device_types.h`, `src/core/device_manager.*`):** Added `LightLook` and an in-RAM `DeviceManager::rememberLightLook()` / `defaultLightLook()` cache that remembers each light's device-screen look across retained-pool eviction and `deactivateAll()`, falls back to confirmed/optimistic live `lightControlState()` when uncached, and clears on `remove()`, `clearPairing()`, and `cancelPendingAdd()`.
- **UI & Portal (`src/ui/light_control.cpp`, `src/ui/picker_shell.*`, `src/portal_service.cpp`, `src/portal_assets.h`, `docs/scenes.md`, `docs/decisions.md`):** Updated `light_control_ui` to record and restore exact HSV/CCT looks (flushing dirty edits on quick exit), seeded new sequence light steps in `picker_shell` from `defaultLightLook()` (preserving mode and values, falling back to `5600 K` / `50%` / `0` tint when unset), and exposed `default_look` in Portal `/api/devices` and the sequence step dialog.
- **Verification:** `native` (`128/128`), `ui_sim` (`45,552 B` free LVGL heap + 4 look-default regressions), `scripts/check_repository_artifacts.py`, and `bleep` (`146,020 B` RAM / `2,110,250 B` flash) all passed after merge.

### Insta360 & Canon Protocol Dump Alignment + Auto-Naming (`feat/protocol-dump-fixes`)

- **Insta360 (`src/devices/insta360/`, `tools/insta360_lab/`, `docs/protocols/devices/insta360-remote.md`):** Validated variable TLV lengths (`data[5] == len - 6`) on GPS `10 80` frames, tightened `isDurationText()`, mapped `2C 02` photo countdown frames to `Photo::Starting`, passed `RemoteProtocol` into `startWake()`, prioritized `firstPoweringOn()` on reconnect, and added `0x07` serial decoding (`decodeCameraSerial`) + `canonicalDisplayName()` auto-naming while keeping `bleName` intact for ORBIT wake.
- **Canon Smartphone BLE (`src/devices/canon_ble/`, `src/core/ble/ble_types.*`, `docs/protocols/devices/canon-smartphone-ble.md`):** Added `0x01A9` manufacturer-data open-pairing-mode priority scoring, two-chunk `0x06`/`0x07` ASCII model-name decoding (`PostPairModelName`) + auto-naming fallback (`canonicalDisplayName()`), `3000 ms` post-pair command deadline, and Write With Response matching Camera Connect while preserving shoot-hardening guards (`2000 ms` wake fallback and `!recordingConfirmed` power-off lock).
- **Verification:** `native` (`127/127`), `run_protocol_labs.py` (`10/10`), `ui_sim` (`45,552 B` free LVGL heap), `test_firmware_update_tools.py` (`7/7`), `check_repository_artifacts.py`, and `bleep` (`145,532 B` RAM / `2,106,582 B` flash) all passed.

### High-Stakes Shoot Hardening (Waves 1 & 2)

- **Wi-Fi, OTA & Main-Loop Resilience:** Added central ref-counted `WifiArbiter` (`WiFi.persistent(false)`, `setAutoReconnect(false)`, two-phase `250 ms` teardown) shared by OTA, Wi-Fi Config, Portal, and Home Assistant; offloaded OTA DNS/TLS checks and HA REST refreshes to bounded worker tasks + async Portal STA join; freed global TLS CA store; raised OTA heap gate (`56 KB / 40 KB`) + `30 s` user-activity gate + `autoUpdateCheck` toggle; added I2C 9-SCL bus clear + touch power-cycle recovery, 8 s Task Watchdog on `loop()`, BM8563 RTC (`0x51`) time cache, opt-in screen auto-off (`PanelSettings` v3), and reset-reason/NVS diagnostics + boot notice overlay.
- **BLE, Mesh, Drivers & Scenes:** Fixed `activeSecurity` mid-SMP deadlock, non-connected `BleCentral::disconnect()` stranding, pre-registered peripheral GATT + clean `deinit(true)` + decoupled `retainRadio()` leases, pre-connect `setConnectionParams`, GATT cache reuse, Zhiyun->Aputure proxy failover + `30 ms` bus pacing, `mesh_seq` NVS key, priority-aware LRU with `motionActive` protection + 7 s transient-drop grace; hardened HA streaming WS parser (>2 KB frames), Tascam/DJI/GoPro/Canon/Insta360/Zhiyun/Aputure/Shark confirmation truth & multi-cam isolation; added best-effort `RunningStop` with RAM execution ledger + `RTC_NOINIT` journal, parallel step waves, upfront 4-BLE-link validation, NVS overflow-vs-missing guard, compact `SceneStore`, and scaled to 12 active instances / 16 scene steps.
- **On-Set UX & Portal:** Added full-bezel red/amber/pulsing tally ring, `MM:SS` take timer, `Rolling`/`Stopped`/`DropAlert` haptics, 4x2 chip grid, accidental-cut/leave/Portal/Forget guards, Cut Guard, Quick Roll, warm scene switching, Arm-While-Connecting, lazy LVGL screen construction (`45.5 KiB` free LVGL heap at end of sim run), and Portal `/api/preflight` + redacted `/api/backup` with `<dialog>` modals.
- **Verification:** `native` (`127/127`), `ui_sim` screenshot traversal + visual inspection, `run_protocol_labs.py` (`8/8`), `test_firmware_update_tools.py` (`7/7`), `check_repository_artifacts.py`, `bleep` (`145,532 B` RAM / `2,104,600 B` flash, 0 `src/` warnings), and `bleep_recovery` (`41,564 B` RAM / `922,016 B` flash) all passed. Older session logs are preserved in Git history.
