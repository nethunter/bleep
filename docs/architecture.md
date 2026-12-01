# Architecture

Ble(e)p (`0.3.6`) runs on an **ESP32-C3 CrowPanel 1.28-inch** round display
(240x240 GC9A01 LCD, CST816D touch, PI4IOE5V6408 I/O expander, haptic motor,
active-low button on GPIO 1). This document describes the implemented software
architecture and clearly separates planned extensions.

## System Overview

```mermaid
flowchart LR
  UI["Round UI (Home, Devices, Scenes, Settings, Portal)<br/>Shared shells: light_control, recorder_shell, picker_shell, ble_pairing_screen"] -->|"loop() commands"| DM["DeviceManager + ActiveInstancePool<br/>(8 logical active, 4 physical BLE groups)"]
  UI -->|"loop() scenes"| SE["SceneService + SceneRunner + SceneTargetLease<br/>(Start / generated or Custom Stop)"]
  DM -->|"DriverCatalog (13 entries, 12 flags)"| DRV["DeviceDrivers (lazy session allocation)"]
  SE --> DM

  DRV -->|"BLE Central / Peripheral"| BLE["BleCentral + PeripheralDispatcher + camera_peripheral<br/>(NimBLE lazy host, serialized connects)"]
  DRV -->|"Panel-Owned Mesh"| MESH["core/mesh: MeshRepository (AMSH v3) + ProxyTransport + PbGattProvisioner"]
  MESH --> BLE
  DRV -->|"On-demand Wi-Fi + WS/REST"| HA["HomeAssistantClient"]

  UI -->|"Explicit entry"| PORTAL["PortalService (Open SoftAP -> LAN HTTP, captive DNS)"]
  UI -->|"Post-Home / Settings"| OTA["FirmwareUpdateService -> Recovery Journal -> Fixed Recovery (ota_0)"]
```

## Main-Loop Ownership & Threading (ADR-010)

All frame parsing, state reduction, GATT writes, Wi-Fi/HTTP work, scene
stepping, persistence, and **all LVGL calls** execute exclusively inside
Arduino `loop()`. NimBLE and Wi-Fi callbacks only enqueue fixed-size byte
chunks/events into bounded FreeRTOS queues or stream buffers, or flip atomic
flags.

## Compile-Time Driver Catalog & Dormant Resources (ADR-002, ADR-035)

- `include/driver_config.h` defaults every `CONFIG_DRIVER_*` flag to `0`;
  `platformio.ini` profiles (`bleep`, `bleep_roboto`, and isolated CI profiles)
  opt in explicitly.
- `src/core/driver_catalog.cpp` exposes immutable flash `DriverDescriptor`
  entries (`13` entries across `12` compile flags — `CONFIG_DRIVER_INSTA360`
  enables both `Insta360 GPS Remote` and `Insta360 Mini Remote`, and
  `CONFIG_DRIVER_SONY_CAMERA` compiles the `action_camera_research` placeholder).
- **ADR-035 dormant-driver invariant:** Static driver objects hold only flash
  metadata and a tiny adapter shell (no static client arrays, protocol buffers,
  or namespace-scope constructors). Driver sessions allocate with `std::nothrow`
  on activation and free on deactivation; shared runtimes (`BleCentral`,
  `MeshRepository`/`ProxyTransport`, `HomeAssistantClient`) are
  reference-counted and torn down when the last user releases them.

## Runtime Registry, Pool & Connection Lifecycle

- **Empty default boot (ADR-012, ADR-032):** Panel boots straight to Home with
  BLE and Wi-Fi off. Factory-reset or fresh panels start with zero saved
  devices (`+ Add device` is transactional per ADR-026: records commit to NVS
  only after pairing identity, protocol readiness, and NVS write succeed).
- **Capacity separation (ADR-034):** Up to `24` saved `DeviceRecord`s, `16`
  NimBLE bonds, `8` active logical instances (`ActiveInstancePool`), and `4`
  simultaneous physical BLE transport groups (`BleSlotKey`).
- **Retained pool & eviction (ADR-022, ADR-025):** Protocol-ready sessions stay
  connected across UI navigation (`ConnectionOwner::Foreground` /
  `ConnectionOwner::Sequence`). When a 5th `BleSlotKey` is acquired, the pool
  evicts the LRU completely unowned, non-pending, non-recording transport group
  (deactivating all logical members sharing that `BleSlotKey`). Ownerless
  sessions that drop unexpectedly are deactivated rather than reconnecting in
  the background.

## Shared Transports & Subsystems

### Bluetooth LE (`src/core/ble/`)
- `BleCentral` initializes NimBLE lazily on first acquisition and pumps async
  teardown until client slots are freed before shutting down.
- Serializes connection initiation and security procedures to avoid ESP32-C3
  `HCI 0x3e` collisions while allowing concurrent discovery and GATT setup on
  established links.
- Scan policy: `+6 dBm` default TX (`CONFIG_BLE_TX_POWER_DBM`), `40/100`
  active scan bursts (`4 s` on / `1.5 s` pause), suspended during connect/SMP,
  `15 s` continuous recovery scan after direct establishment failure, and
  per-client `connectPriority` (recorders -> lights -> cameras).
- Peripheral services (`src/devices/camera_peripheral/gatt.cpp`,
  `PeripheralDispatcher`) register `0xCE80` (Insta360) and `0x1812` HID
  (Phone Camera) before any peer connects; disconnected pairing advertisements
  share the single legacy advertiser cleanly (`12 s` alternation when both
  Insta360 profiles need discovery).

### Panel-Owned Bluetooth Mesh (`src/core/mesh/`)
- One `BleSlotKey {DriverId::PanelOwnedMesh, 1}` serves both `Aputure Light`
  and `Zhiyun Light` members provisioned into the panel-owned mesh (`AMSH` v3).
- `ProxyTransport` prefers a Zhiyun peer whenever any active mesh user is
  `ZhiyunLight` (so `0xFEE9` proprietary control and `0x1828` Mesh Proxy share
  one BLE slot). See [bluetooth-mesh-core.md](protocols/system/bluetooth-mesh-core.md).

### Home Assistant (`src/devices/home_assistant/`)
- Single shared HTTP/WebSocket client for up to `4` entities (`light`,
  `switch`, `input_boolean`, `button`, `scene`, `script`). Shares no BLE slot
  and returns Wi-Fi to `WIFI_OFF` when the last owner exits. See
  [home-assistant-local.md](protocols/devices/home-assistant-local.md).

### Portal & Settings (`src/portal_service.*`, `src/ui.cpp`, `src/wifi_configuration.*`)
- **Portal (ADR-011, ADR-027):** Physically entered from Home; cancels active
  scenes/links; opens `Bleep-Setup-XXXXX` (`WIFI:T:nopass`, captive DNS + HTTP
  interception per [captive-portal-discovery.md](protocols/system/captive-portal-discovery.md))
  and optionally hands off to studio LAN HTTP (`http://<ip>`, `bleep.local`
  best-effort) with per-session `PORTAL_NONCE`, no CORS, and 10 min timeout.
- **Settings (ADR-031, ADR-047):** Stays `WIFI_OFF` until explicit
  **Settings > Wi-Fi** scan (16 strongest SSIDs, masked password prompt,
  non-destructive replace, **Forget network** preserves HA config). Includes
  scrollable About (version, commit, commit date, license), sanitized System
  Info, haptic toggle, Firmware Update, and 3 s hold Factory Reset.

### Signed Firmware Updates & Fixed Recovery (`src/firmware_update.*`, `recovery/`)
- Schema-2 partition layout (`recovery` `0x10000/0x100000`, `journal`
  `0x110000/0x10000`, `ota_0` `0x120000/0x2D0000`). Post-Home 5 s startup
  check, quiet-main recovery refresh (ADR-048), ECDSA P-256 verification, 10 s
  main health gate, and verified Factory Reset. See
  [firmware-update.md](protocols/system/firmware-update.md).

## UI Architecture, Memory & Haptics

- **Resident vs transient screens:** Home (`4` mode tiles: Devices, disabled
  Groups, Scenes, Portal; plus Settings cog) and Devices remain lightweight;
  specialized/shared control screens, Settings, Portal, and edit overlays
  allocate on demand and release inactive screens (`ui::releaseInactiveScreens()`).
- **Shared UI shells (`src/ui/`):**
  - `round_page.*` & `title_marquee.h`: shared circular geometry and single-line scrolling headers;
  - `light_control.*`: capability-driven light screen shared by Aputure, Zhiyun, and HA lights;
  - `recorder_shell.*` & `recorder_screen_controller.*`: shared ready/recording/power/pairing screen used by Canon Smart, Tascam X8, GoPro, Insta360, DJI Osmo, and Phone Camera;
  - `ble_pairing_screen.*`: bounded 4-candidate onboarding picker + retry UI;
  - `picker_shell.*`, `rename_prompt.*`, `wifi_password_prompt.*`: scene/device editing & masked round keypads.
- **Display & memory budget:** Two 15-row DMA display strips, `64 KiB` LVGL
  memory pool (`LV_MEM_SIZE` in `lv_conf.h` / `ui_sim`), and `>= 56 KB` free
  heap / `>= 40 KB` largest block guard before starting early HA Wi-Fi alongside
  NimBLE (`~0x7800` contiguous allocation).
- **Haptics (`src/haptic_feedback.*`):** Short crisp tap on accepted press,
  double tick on Ready, two uneven pulses on Back, two strong pulses on error;
  disabled for scrolls/cancelled touches.

## Persistence (`"studio"` NVS Namespace)

| NVS Key | Store Class | Magic & Schema | Boundary / Notes |
| --- | --- | --- | --- |
| `devices` | `ConfigStore` | `STDV` v2 (`4224 B` max) | Up to 24 `DeviceRecord`s; FNV-1a checksummed; preserves dormant records |
| `scenes` | `SceneStore` | `SCN1` v4 (`16 KiB` max) | Ordered Start/Stop steps + `stopMode`; FNV-1a checksummed |
| `ha_config` | `HomeAssistantConfigStore` | `HACF` v1 | Wi-Fi SSID/password + HA URL/token (separate from `devices` backup) |
| `mesh` | `mesh::Store` | `AMSH` v3 (`2048 B` max) | Mesh keys, IV index, `sequenceHighWater`, up to 24 `NodeRecord`s |
| `panel_settings` | `PanelSettingsStore` | v2 (reads v1 haptics) | Haptic toggle + OTA channel (`Stable` / `Development`) |
| `fw_update` | `firmware_update` | — | Dismissed release sequence & update metadata |

*(Note: `recovery/main.cpp` also reads/writes the raw `0x110000` recovery journal partition directly.)*

## Planned (Not Yet Implemented)

- **Capability-safe Groups (ADR-007):** Home `Groups` tile is currently disabled.
- **Scene Phase 6 extensions:** `Parallel` step execution, `Groups` targets, power-loss execution journal (`ADR-008`), and Portal config import/export.
- **ESP-IDF Kconfig migration (ADR-002):** replace PlatformIO `-D CONFIG_DRIVER_*` flags when moving to Arduino-as-component.
- **Full Canon Wi-Fi/CCAPI (`ADR-015`)**, **Sony RMT-P1BT**, and **Deity PR4**.
