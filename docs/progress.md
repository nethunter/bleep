# Project Progress

Live status, verified build/test measurements, open hardware gates, and the
latest session summaries. Per [AGENTS.md](../AGENTS.md), keep at most the
latest 5 session entries here; complete historical logs live in Git history.

## Current Baseline

- **Firmware version:** `0.3.6` (`custom_firmware_version` in [platformio.ini](../platformio.ini))
- **Git base:** `main` @ `5ad1f8b` (working tree includes pending codebase/doc cleanup)
- **Target hardware:** CrowPanel 1.28" ESP32-C3 (`bleep` on `ota_0`, fixed `bleep_recovery` via `partitions/bleep_recovery.csv`)

## Latest Verified Build, Test & Memory Snapshot

| Check / Environment | Result | Notes & Measurements |
| --- | --- | --- |
| `platformio test -e native` | **PASSED (102/102)** | Current working tree; protocol, mesh, registry, scene, and BLE logic |
| `platformio run -e ui_sim` + `.pio/build/ui_sim/program` | **PASSED** | Full 240x240 screenshot traversal; 64 KiB LVGL heap (`25,424 B` free, `62%` used, `12,675 B` peak) |
| `tools/run_protocol_labs.py` | **PASSED (8/8)** | `gopro_lab` `5/5`, `insta360_lab` `3/3` |
| `scripts/test_firmware_update_tools.py` | **PASSED (7/7)** | Signed manifest, rollback, and layout checks |
| `scripts/check_repository_artifacts.py` + Markdown links | **PASSED** | Zero broken local links across all `.md` files; zero private host paths; manual PDFs unchanged |
| `platformio run -e bleep` | **PASSED** | ESP32-C3 (`44.9%` RAM: `147,220 B` / `327,680 B`; `69.5%` flash: `2,050,738 B` / `2,949,120 B`) |
| `platformio run -e bleep_recovery` | **PASSED** | Compile-only check (`12.7%` RAM: `41,564 B`; `87.9%` flash: `921,782 B`) |
| `platformio run -e bleep -t upload` | **PASSED** | Flashed to `ota_0` (`0x00120000`) over USB serial (`esptool.py`, hash verified, RTS reset) |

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

- Verify UI, Portal, Devices, and Scenes on the freshly flashed CrowPanel 1.28" unit (`lv_conf.h` widget/font trim), and run CI to verify `bleep_roboto` and isolated driver profiles.

## Recent Sessions

### Codebase Cleanup & Documentation / RE Restructure (pending commit)

- **Codebase & assets:** Deleted dead files (`src/core/factory_reset.{h,cpp}`, `recovery/sim.cpp`, `tools/mesh_lab/mixed_light_cycle.py`, 9 unreferenced images in `website/assets/`), removed unused methods/constants across `src/`, `sim/`, and `test/`, gated `LV_FONT_ROBOTO_12` + disabled unused LVGL widgets (`LIST`, `KEYBOARD`, `MSGBOX`) in [lv_conf.h](../include/lv_conf.h), and removed the hazardous `26 0E` group power-on command (`vendor-power-get` / `vendor-power-soak`) from `tools/mesh_lab/mesh_probe.py`.
- **Protocol & RE docs:** Reorganized `docs/protocols/` into `guides/`, `system/` (including shared `bluetooth-mesh-core.md`), and `devices/` (12 canonical device specs — adding 6 previously missing protocols, unifying Zhiyun and Insta360, resolving Aputure `26 0E`/unicast contradictions, and stripping private local paths while preserving all SHA-256 capture hashes and vectors).
- **Core docs & checks:** Consolidated [decisions.md](decisions.md) (`ADR-001`..`ADR-049` intact), [architecture.md](architecture.md), [device-support.md](device-support.md), [scenes.md](scenes.md), [implementation-roadmap.md](implementation-roadmap.md), and replaced the 6,679-line append-only `docs/progress.md` with this live snapshot. Left `docs/manual/manual.md` and manual PDFs untouched.
- **Verification:** `native` (`102/102`), `ui_sim` screenshot traversal, `run_protocol_labs.py` (`8/8`), `test_firmware_update_tools.py` (`7/7`), `check_repository_artifacts.py`, Markdown link checks, `bleep` (`147,220 B` RAM / `2,050,738 B` flash), `bleep_recovery` compile (`41,564 B` RAM / `921,782 B` flash), and USB flash upload of `bleep` to `ota_0` all succeeded.

### 2026-09-07 (`0.3.6` baseline @ `5ad1f8b`)

- Completed September website performance & accessibility pass (`modern-web-guidance` audit, deferred Three.js/STL import, fixed preview height, keyboard/screen-reader improvements, live deploy verified at `https://bleep.hml.tech`) and confirmed `bleep` compiled at `147,116 B` RAM / `2,034,684 B` flash. Older session logs are preserved in Git history.
