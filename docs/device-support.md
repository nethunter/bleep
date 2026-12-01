# Device Support

Authoritative compatibility ledger and driver contract for Ble(e)p (`0.4.0`).
Ble(e)p separates link/ACK acceptance from device-reported state and physical
verification: exact-model confirmation never automatically generalizes to
untested sibling models.

## Master Compatibility Matrix

| Category | Catalog Entry (`DriverId`) | Exact Model(s) | Status | Key Capabilities | Protocol Spec & Open Hardware Gates |
| --- | --- | --- | --- | --- | --- |
| Motion | `Shark Nano II` (`1`) | iFootage Shark Nano II | **Supported** | Keypoints A–H, timing, direction, loop, joystick, run/progress, battery | [ifootage-shark-nano-ii.md](protocols/devices/ifootage-shark-nano-ii.md) — verified |
| Lighting | `Aputure Light` (`6`) | amaran Ace 25c, amaran Ray 60c, Aputure MC Pro, Aputure MT Pro | **Supported (bounded)** *(MT Pro labels as MC Pro)* | Power, CCT/tint, RGB, brightness, **Set look + On** (optimistic) | [aputure-sidus-mesh.md](protocols/devices/aputure-sidus-mesh.md) — **Open:** 4-fixture unicast isolation, Pano 60c/120c, UUID-prefix MT/MC split, soak |
| Lighting | `Zhiyun Light` (`9`) | Zhiyun MOLUS X100, X60RGB | **Experimental** *(bench verified)* | Power, CCT (`100 K`), brightness (read-back confirmed); X60RGB adds RGB/HSI | [zhiyun-molus.md](protocols/devices/zhiyun-molus.md) — **Open:** 2nd same-model selector allocation, non-gateway drop/fallback, soak |
| Camera | `Canon (Trigger)` (`4`) | Canon EOS R6 Mark II, Mark III | **Supported** | Stateless BR-E1 `RecordTrigger` (`0x88`/`0x08`, no readback) | [canon-br-e1-trigger.md](protocols/devices/canon-br-e1-trigger.md) — verified |
| Camera | `Canon (Smart)` (`2`) | Canon EOS R6 Mark II, Mark III | **Supported (bounded)** | Bonded BLE pairing, `RecordStart`/`RecordStop`, confirmed state, wake, power-off | [canon-smartphone-ble.md](protocols/devices/canon-smartphone-ble.md) — **Open:** forget/re-pair, coexistence; Wi-Fi/CCAPI Blocked |
| Camera | `GoPro` (`10`) | GoPro MAX2 | **Supported** | Bonded pairing, `RecordStart`/`RecordStop`, Encoding state, Sleep + wake | [gopro-open-gopro.md](protocols/devices/gopro-open-gopro.md) — **Open:** camera-button sync, forget/re-pair, multi-GoPro, coexistence, other models |
| Camera | `Insta360 GPS Remote` (`11`) | Insta360 X3, X4, X4 Air, X5 | **Supported** | Peripheral `0xCE80`, state-gated Start/Stop, shutdown, ORBIT wake | [insta360-remote.md](protocols/devices/insta360-remote.md) — **Open:** X5 returning wake address-route recheck; GO 3 candidate untested |
| Camera | `Insta360 Mini Remote` (`15`) | Insta360 X5 (capture), X6 (power/wake) | **Experimental candidate** | Exact `Insta360 Mini Remote` ADV, `0x55` state, shutdown (`CAMERA OFF`), ORBIT wake | [insta360-remote.md](protocols/devices/insta360-remote.md) — **Open:** X6 Start/Stop & status panel run; X5 Mini & GO Ultra hardware checks |
| Camera | `DJI Osmo` (`12`) | DJI Osmo Action 5 Pro, Osmo 360 | **Supported (bounded)** | 4-digit pairing verify, `RecordStart`/`RecordStop`, status push | [dji-osmo.md](protocols/devices/dji-osmo.md) — **Open:** reconnect, forget/re-pair, coexistence |
| Camera | `Phone Camera` (`14`) | Google Pixel 9 (verified); iOS/Android candidates | **Experimental (Pixel 9 verified)** | Bonded BLE HID (`0x1812`) Volume Up `RecordTrigger` | [phone-camera-hid.md](protocols/devices/phone-camera-hid.md) — **Open:** iPhone, Galaxy, OnePlus, Xiaomi/Redmi, multi-phone |
| Camera | `Sony Camera` (`13`) | Sony Alpha / Cinema Line | **Research / Blocked** | Placeholder (`CAPTURE REQUIRED`) — no record committed | [sony-rmt-p1bt.md](protocols/devices/sony-rmt-p1bt.md) — **Open:** full BLE capture |
| Recorder | `Portacapture X8` (`5`) | Tascam Portacapture X8 + AK-BT1 | **Supported (bounded)** | `RecordStart`/`RecordStop`, confirmed state + reconnect restore | [tascam-portacapture-x8.md](protocols/devices/tascam-portacapture-x8.md) — **Open:** battery/media/mixer fields, other models |
| Recorder | — | Deity PR4 | **Later** | Not started | Unresearched |
| Action | `Entity` (`3`) | Home Assistant (`light`, `switch`, `input_boolean`, `button`, `scene`, `script`) | **Experimental** *(mixed sequence verified)* | Up to 4 entities over local HTTP/WS (`TurnOn`/`TurnOff`/`Press`/`Activate`) | [home-assistant-local.md](protocols/devices/home-assistant-local.md) — **Open:** all 6 domains, auth error recovery, 10-cycle teardown soak |

## Runtime Pool & Shared Transport Notes

- **Pool limits:** `24` saved devices, `16` NimBLE bonds, `12` logical active
  instances, and `4` simultaneous physical BLE transport groups (`BleSlotKey`).
- **Ownerless drop policy (ADR-025):** protocol-ready sessions stay connected
  across navigation, but if an **ownerless** retained session drops
  unexpectedly, it is deactivated rather than reconnecting in the background.
- **Cross-brand Mesh Proxy:** all panel-provisioned `Aputure Light` and
  `Zhiyun Light` fixtures share `BleSlotKey {PanelOwnedMesh, 1}` (`1` BLE slot
  total). A single nearby factory-reset light auto-selects after `750 ms`;
  2–4 candidates show the bounded picker.
- **Canon pairing modes:** BR-E1 (`Canon (Trigger)`) and Camera Connect
  (`Canon (Smart)`) use separate camera menus and bonds. Already-saved/bonded
  Canon bodies are excluded when adding another camera; use **Forget** before
  switching a saved entry to a different body.

## Adding a Future Driver

Every new driver under `src/devices/<device>/` must define:

1. stable `DriverId` and `stableId` string;
2. `CONFIG_DRIVER_*` flag in `include/driver_config.h` and `platformio.ini` profiles;
3. discovery, pairing, and reconnect rules;
4. persistence schema with secrets separated (`ha_config`/`mesh` pattern);
5. capability flags and typed commands;
6. state fields and truthful quality rules (`Confirmed` vs `Optimistic` vs `Unknown`);
7. shared UI shell integration (`light_control`, `recorder_shell`, `ble_pairing_screen`);
8. protocol specification in `docs/protocols/devices/<device>.md` + native tests (`test/`);
9. explicit hardware verification notes and open gates;
10. flash/RAM/heap measurements.

**Dormant-resource checklist (ADR-035):**
- Zero session arrays, protocol buffers, or non-trivial namespace-scope
  constructors in static driver objects (verify isolated profile ELF symbols
  with `scripts/check_driver_isolation.py`).
- Checked `std::nothrow` session allocation on `activate()` and release on
  `deactivate()`; inactive configured records use registry metadata only.
- Reference-counted shared runtimes; Wi-Fi returns to `WIFI_OFF` after the last
  network owner exits.
- Callbacks only enqueue bounded bytes/flags; all parsing, GATT writes, and LVGL
  access stay in `loop()`.
- Never add brand-specific conditionals to `SceneRunner`.
