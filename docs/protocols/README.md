# Protocol Research & Specifications

Evidence-backed wire, transport, and system protocol documentation for Ble(e)p.
Public docs retain only extracted golden vectors, annotated behavior, SHA-256
hashes of private source captures, confidence labels, and unresolved fields —
never raw captures, radio addresses, credentials, or private filesystem paths.

## Coverage matrix

### Device wire protocols (`devices/`)

| Protocol | Status | Source | Tests / Lab | Spec |
| --- | --- | --- | --- | --- |
| iFootage Shark Nano II | Confirmed | `src/devices/shark_nano_ii/` | `device_protocol_cases.inc` | [ifootage-shark-nano-ii.md](devices/ifootage-shark-nano-ii.md) |
| Aputure / amaran Sidus Mesh | Confirmed (bounded) / Research | `src/devices/aputure_light/` | `mesh_light_cases.inc`, `tools/mesh_lab/` | [aputure-sidus-mesh.md](devices/aputure-sidus-mesh.md) |
| Zhiyun MOLUS (X100 / X60RGB) | Experimental (bench verified) | `src/devices/zhiyun_light/` | `mesh_light_cases.inc`, `tools/mesh_lab/` | [zhiyun-molus.md](devices/zhiyun-molus.md) |
| Canon BR-E1 Trigger | Confirmed | `src/devices/canon_trigger/` | `device_protocol_cases.inc` | [canon-br-e1-trigger.md](devices/canon-br-e1-trigger.md) |
| Canon Smartphone BLE | Confirmed (bounded) | `src/devices/canon_ble/` | `device_protocol_cases.inc` | [canon-smartphone-ble.md](devices/canon-smartphone-ble.md) |
| GoPro Open GoPro BLE | Confirmed (MAX2) | `src/devices/gopro/` | `device_protocol_cases.inc`, `tools/gopro_lab/` | [gopro-open-gopro.md](devices/gopro-open-gopro.md) |
| Insta360 GPS & Mini Remote | Confirmed (X5) / Implemented candidate (X6) | `src/devices/insta360/` | `device_protocol_cases.inc`, `tools/insta360_lab/` | [insta360-remote.md](devices/insta360-remote.md) |
| DJI Osmo BLE | Confirmed (bounded) | `src/devices/dji_osmo/` | `device_protocol_cases.inc` | [dji-osmo.md](devices/dji-osmo.md) |
| Phone Camera BLE HID | Confirmed (Pixel 9) / Experimental | `src/devices/phone_camera/`, `src/devices/camera_peripheral/` | `ble_cases.inc` | [phone-camera-hid.md](devices/phone-camera-hid.md) |
| Sony RMT-P1BT | Research / Blocked | `src/devices/action_camera_research/` | — | [sony-rmt-p1bt.md](devices/sony-rmt-p1bt.md) |
| Tascam Portacapture X8 (AK-BT1) | Confirmed (bounded) | `src/devices/tascam_x8/` | `device_protocol_cases.inc` | [tascam-portacapture-x8.md](devices/tascam-portacapture-x8.md) |
| Home Assistant Local (REST + WS) | Experimental (hardware verified) | `src/devices/home_assistant/` | `device_protocol_cases.inc` | [home-assistant-local.md](devices/home-assistant-local.md) |

### Internal & shared system protocols (`system/`)

| Subsystem | Source | Tests | Spec |
| --- | --- | --- | --- |
| Shared Bluetooth Mesh Core | `src/core/mesh/`, `src/devices/aputure_light/crypto.*` | `mesh_light_cases.inc` | [bluetooth-mesh-core.md](system/bluetooth-mesh-core.md) |
| Captive Portal Discovery | `src/captive_dns_codec.*`, `src/portal_service.cpp` | `captive_dns_cases.inc` | [captive-portal-discovery.md](system/captive-portal-discovery.md) |
| Signed Firmware Update & Recovery | `src/firmware_update.*`, `src/core/recovery_journal.*` | `firmware_update_cases.inc`, `scripts/test_firmware_update_tools.py` | [firmware-update.md](system/firmware-update.md) |

### Reverse-engineering methodology (`guides/`)

| Guide | Purpose | Link |
| --- | --- | --- |
| Android BLE Capture Workflow | Synchronized screen recording + `adb bugreport` HCI snoop workflow | [capture-workflow.md](guides/capture-workflow.md) |
| Desktop BLE Protocol Harnesses | Role selection, CoreBluetooth peripheral & Bleak central lab patterns | [desktop-protocol-harness.md](guides/desktop-protocol-harness.md) |

## Confidence labels & privacy rules

- `Confirmed`: repeated capture-backed or hardware behavior with correlated state and, for physical commands, independent physical observation.
- `Research`: captured behavior whose limits, semantics, or edge cases remain incomplete.
- `Hypothesis`: proposed interpretation needing a discriminating capture or hardware test.
- `Blocked`: missing evidence is named; implementation must not guess.

Never commit raw packet captures, bugreports, pairing keys, serial numbers, or
private host paths. When adding or updating a protocol:

1. Follow [capture-workflow.md](guides/capture-workflow.md) (and [desktop-protocol-harness.md](guides/desktop-protocol-harness.md) when prototyping on desktop).
2. Extract minimal sanitized golden vectors and record source capture SHA-256 hashes.
3. Document wire framing, initialization order, state truthfulness rules, unresolved fields, and hardware gates under `devices/` (or `system/`) in the same tranche as code changes.
