# Architecture Decisions

Accepted and historical architectural decisions for Ble(e)p (`ADR-001`..`ADR-049`).
ADR numbers are never renumbered because source comments and docs reference
them. Superseded entries remain as short tombstones pointing to their
replacements; partially superseded entries note the active correction inline.

## Status Index

- **Active core & lifecycle:** ADR-001, 003, 004, 007, 008, 010, 011, 012, 020, 021, 022 (amended by 025), 025, 026, 027, 031 (amended by 047), 032 (migr. removed by 044), 033, 034, 035, 037 (migr. removed by 044), 044, 046, 047, 048.
- **Active drivers & protocols:** ADR-006 (CCAPI planned), 015, 016, 017, 018, 023, 024 (amended by 038/041), 029 & 030 (reconciled with 2026-09-03 shared Zhiyun routing + read-back), 036, 038, 039, 041, 042, 043, 049.
- **Superseded / historical tombstones:** ADR-002 (PlatformIO today; Kconfig future), 005 (import out of scope), 009 (-> 011), 013 (-> 022/032/034/044), 014 (-> 015/017/022), 019 (-> 037), 028 (-> 029/030/038/044), 040 (-> 041), 045 (-> 046).

---

## ADR-001: Direct on-device control
- **Status:** Accepted
- **Decision:** Device integrations and scene execution run directly on the ESP32-C3 panel without an external hub.

## ADR-002: Compile-time driver selection
- **Status:** Accepted (PlatformIO `build_flags` + `include/driver_config.h` today; ESP-IDF Kconfig planned)
- **Decision:** Compile-time `CONFIG_DRIVER_*` flags exclude disabled drivers from the binary; runtime enable/disable controls behavior without reclaiming flash.

## ADR-003: Drivers and instances are separate
- **Status:** Accepted
- **Decision:** Immutable driver descriptors stay separate from persistent `DeviceRecord` instances so dormant records survive builds that omit their driver.

## ADR-004: Unified capability UI
- **Status:** Accepted
- **Decision:** Reuse shared UI shells by device type and capability (`light_control`, `recorder_shell`, `picker_shell`) rather than per-brand screens; Shark keeps specialized keypoint controls.

## ADR-005: Amaran onboarding supports two paths
- **Status:** Partially superseded by ADR-024 / ADR-038
- **Decision:** Ble(e)p provisions factory-reset fixtures onto its own mesh (`Aputure Light`). Importing an existing third-party Sidus mesh is out of current product scope.

## ADR-006: Canon supports Bluetooth and HTTP
- **Status:** Accepted (BLE paths implemented; Wi-Fi CCAPI planned)
- **Decision:** Support Canon BR-E1 trigger and Camera Connect BLE/CCAPI as distinct paths; BLE-only control reports state only where notifications prove it.

## ADR-007: Groups are capability-safe
- **Status:** Accepted (Planned — not yet implemented)
- **Decision:** Groups will expose only capabilities shared by all enabled members.

## ADR-008: Scenes are ordered and reversible
- **Status:** Accepted (Start/Stop, waits, parallel step waves, and RTC-noinit execution journal implemented; `Groups` remain Phase 6)
- **Decision:** Scenes execute ordered actions and waits with deterministic reverse/inverse Stop generation by default (`ADR-037`). Consecutive `parallelSafe` actions targeting distinct devices batch into concurrent waves while preserving barriers at waits and duplicate targets; an `RTC_NOINIT_ATTR` execution journal (`SCJ1` + CRC) records armed scene state across unexpected resets.

## ADR-009: Administration is USB-only
- **Status:** Superseded by ADR-011 — USB PPP/SLIP portal replaced by dedicated temporary Wi-Fi SoftAP / LAN Portal.

## ADR-010: Main-loop ownership
- **Status:** Accepted (clarified for bounded blocking-network workers)
- **Decision:** All frame parsing, state mutation, GATT writes, scene steps, NVS writes, and LVGL calls run in Arduino `loop()`; NimBLE/Wi-Fi callbacks only enqueue bounded bytes or flip flags. **Addendum:** blocking lwIP DNS/TLS/HTTP I/O (OTA manifest checks and Home Assistant REST refreshes) may run on bounded short-lived FreeRTOS worker tasks that hand raw results back via mutex/queue/flags so `loop()` remains non-blocking and retains sole state/LVGL/GATT ownership.

## ADR-011: Administration uses a dedicated temporary AP mode
- **Status:** Accepted
- **Decision:** Portal runs only on explicit panel entry (suspending scenes and device links), serves over temporary open SoftAP or station handoff, and tears down Wi-Fi on exit or 10 min timeout.

## ADR-012: Boot always opens Home
- **Status:** Accepted
- **Decision:** Startup renders neutral Home with radios off; connections start only when a device, scene, Portal, or post-Home OTA check requests them.

## ADR-013: Advance the multi-device foundation before feasibility spikes
- **Status:** Superseded by ADR-022, ADR-032, ADR-034, and ADR-044 — historical Shark-only 8-record v1 bootstrap; superseded by 24-record v2 registry, empty default boot, and retained link pool.

## ADR-014: Canon BLE exposes an honest record trigger
- **Status:** Superseded by ADR-015, ADR-017, and ADR-022 — established stateless BR-E1 `RecordTrigger` (`0x88`/`0x08`) prior to the multi-link pool.

## ADR-015: Canon exposes Trigger and Smart drivers
- **Status:** Accepted (Trigger verified; Smart BLE implemented; Wi-Fi/CCAPI Blocked)
- **Decision:** Expose `Canon (Trigger)` (BR-E1) and `Canon (Smart)` (smartphone BLE / future CCAPI) as separate drivers.

## ADR-016: Tascam X8 record-control tranche
- **Status:** Accepted (hardware-verified bounded record control)
- **Decision:** `Portacapture X8` (`DriverId::TascamX8`) uses AK-BT1 COBS framing (`docs/protocols/devices/tascam-portacapture-x8.md`), explicit `RecordStart`/`RecordStop`, and recorder-originated `DR` status confirmation.

## ADR-017: Canon smartphone BLE ships beside Trigger
- **Status:** Accepted (BLE-only scope verified on EOS R6 Mark II/III; Wi-Fi/CCAPI Blocked)
- **Decision:** `Canon (Smart)` (`DriverId::CanonBle`) runs confirmation-first smartphone BLE pairing (`00010000-...`) and explicit `00 10`/`00 11` shooting with `00030031` notifications (`docs/protocols/devices/canon-smartphone-ble.md`); it never triggers `00020002` Wi-Fi handoff.

## ADR-018: Canon BLE power is explicit and non-destructive
- **Status:** Accepted
- **Decision:** Opening `Canon (Smart)` sends wake `03` automatically; power-down `05` is explicit, blocked while recording/pending, and confirmed only after GAP disconnect. Back releases ownership without powering the camera off.

## ADR-019: Scenes use authored Start and Stop sequences
- **Status:** Superseded by ADR-037 — replaced authored-Stop default with generated reverse/inverse Stop (Custom Stop remains an explicit override).

## ADR-020: Sequence runs hold concurrent device links
- **Status:** Accepted (amended by ADR-022 & shoot-hardening addendum)
- **Decision:** Opening a scene prepares targets concurrently (`Connecting` -> `Ready`, acquiring recorders -> lights -> cameras, with early HA start when heap allows), holds links across Start/armed/Stop, transfers intersection targets across scene switches without gaps, and fails fast (`Re-pair <device>`) on repeated pairing rejection. Short button press dispatches primary Start/Stop; long hold navigates Back. **Addendum:** `RunningStop` is best-effort across all targets (never aborting on the first failure) and consults a per-step execution ledger so unstarted blind toggles are skipped; `IdleArmed`/`RunningStart` guards `Done`, `<`, and Back/Home holds behind a `"Still recording"` confirmation prompt; optional **Cut guard** requires a 2-tap or `500 ms` hold to cut; navigating Back from `Ready` to the Scenes list preserves held links for warm scene switching.

## ADR-021: One shared BLE central owns transport mechanics
- **Status:** Accepted
- **Decision:** One lazily initialized `BleCentral` owns NimBLE host lifecycle, scanning (suspended during connect/security), serialized connection initiation (`HCI 0x3e` mitigation), bounded event/adv queues, and async client retirement; device clients own protocol framing and GATT setup.

## ADR-022: Protocol-ready device links persist in a bounded pool
- **Status:** Accepted (ownerless-drop rule amended by ADR-025)
- **Decision:** `ActiveInstancePool` retains up to `CONFIG_MAX_ACTIVE_INSTANCES` (12, per `ADR-034`) logical sessions across navigation over up to `CONFIG_MAX_ACTIVE_LINKS` (4) physical BLE transport groups (`BleSlotKey`). Eviction is priority-aware LRU (sleeping `retainWhileDisconnected` sessions before idle live links; never evicting owned sessions, pending commands, confirmed recordings, or active motor motion). Peripheral-only drivers hold a ref-counted radio lease (`BleCentral::retainRadio()`) decoupled from central link slots. Per `ADR-025`, an ownerless session that drops unexpectedly is deactivated after a bounded `7 s` transient-RF grace window rather than reconnecting indefinitely in the background.

## ADR-023: Bounded local Home Assistant entity client
- **Status:** Experimental (mixed-scene 4-link BLE + HA Start/Stop verified; full domain/soak gate open)
- **Decision:** Support up to 4 HA entities (`light`, `switch`, `input_boolean`, `button`, `scene`, `script`) via local plaintext HTTP REST + `/api/websocket` (`docs/protocols/devices/home-assistant-local.md`). Lights are power-only. Preparation acquires physical BLE targets before HA Wi-Fi unless free heap (`>= 56 KB`, largest block `>= 40 KB`) permits early Wi-Fi start (`SceneRunner::setEarlyNetworkPolicy`). Authenticated subscriptions are command-ready even when REST state reads defer under heap pressure.

## ADR-024: Userspace PB-GATT and Mesh Proxy for the first Amaran tranche
- **Status:** Partially superseded by ADR-038 (naming) and ADR-041 (unicast power, no `26 0E` polling)
- **Decision:** Implement userspace Bluetooth Mesh PB-GATT (`0x1827`) + Mesh Proxy (`0x1828`) + AES-CMAC/CCM (`docs/protocols/system/bluetooth-mesh-core.md`) with 256-sequence block persistence (`SequenceAllocator`) and composition-driven vendor model binding (`docs/protocols/devices/aputure-sidus-mesh.md`). Generic OnOff (`0x1000`) is a shadow model used only for reachability, never emitter power.

## ADR-025: Battery-conscious runtime policy does not replace input protection
- **Status:** Accepted (7-day hardware endurance gate open; shoot-hardening addendum)
- **Decision:** Default `+6 dBm` BLE TX power (`CONFIG_BLE_TX_POWER_DBM`), 40/100 scan bursts (4 s on / 1.5 s pause; boosted to 60/100 during interactive foreground/sequence connect waits), 30–50 ms ready connection intervals (`>= 5 s` supervision timeout), Wi-Fi modem sleep under a central ref-counted `WifiArbiter` (`WiFi.persistent(false)`, `WiFi.setAutoReconnect(false)`, two-phase `250 ms` settle before `WIFI_OFF`), continuous backlight by default with an opt-in screen auto-off timer (`PanelSettings::screenAutoOffSec`, default `0` = Always On; waking touch/button input is swallowed until release while radios and scenes stay live), and a bounded `7 s` transient-drop grace before ownerless deactivation. Hardware assembly replaces CrowPanel D1 with an external 1N5819 (`hardware/README.md`).

## ADR-026: Add-device pairing is transactional
- **Status:** Accepted
- **Decision:** New physical devices remain provisional and invisible to registries/scenes/NVS until pairing, protocol readiness, and NVS persistence all succeed; cancel/Back/failure rolls back provisional peers, bonds, and mesh nodes.

## ADR-027: Portal administration is configuration-only and physically entered
- **Status:** Accepted
- **Decision:** Portal edits committed devices, scenes, and Wi-Fi/HA config only; physical pairing and device control stay on the panel. Uses a per-entry `PORTAL_NONCE`, no CORS, `Cache-Control: no-store`, and `X-Frame-Options: DENY` over trusted local HTTP.

## ADR-028: X100 uses shared panel-owned provisioning and confirmed direct control
- **Status:** Superseded by ADR-029, ADR-030, ADR-038, and ADR-044 (`Zhiyun Light` multi-instance driver + `AMSH` v3 store).

## ADR-029: One multi-instance Zhiyun Light driver selects captured model profiles
- **Status:** Experimental (reconciled with 2026-09-03 capture & current code)
- **Decision:** Expose up to 4 instances under one `Zhiyun Light` driver (`DriverId::ZhiyunLight = 9`), detecting X100 (`pl105`) or X60RGB (`plx104`) from advertising/`0x2003` identity (`docs/protocols/devices/zhiyun-molus.md`). **Code/evidence update (2026-09-03):** both X100 and X60RGB confirm all fields (power, brightness, CCT, hue, saturation) strictly via read-back (`sel 80 00`) rather than setter echoes (`sel 80 01`), and attach to the shared panel-owned gateway (`ADR-030`).

## ADR-030: One panel-owned mesh is one cross-brand transport group
- **Status:** Accepted (reconciled with 2026-09-03 capture & current code)
- **Decision:** Aputure/amaran and Zhiyun nodes provisioned into the panel-owned mesh share `BleSlotKey {DriverId::PanelOwnedMesh, 1}` and one retained proxy connection (`ProxyTransport` selects a Zhiyun-qualified peer whenever any active member is `ZhiyunLight`, routing both `0x1828` Mesh PDUs and `0xFEE9` Zhiyun frames). The 2026-09-03 ZY Vega capture disproved the earlier "no shared Zhiyun routing" assumption (caused by a hardcoded `selector = 1` reply-matching defect); each Zhiyun node now uses its persisted `routingSelector` in `AMSH` v3 with serial member init (`300 ms` settle).

## ADR-031: Local settings stay radio-free and factory reset erases all NVS
- **Status:** Accepted (Wi-Fi config amended by ADR-047)
- **Decision:** Opening Settings stays `WIFI_OFF`; About shows version/commit/date/license, System Info shows sanitized diagnostics, haptics persist in settings, and Factory Reset (3 s hold) routes through fixed recovery to install verified stable and erase NVS (`ADR-046`).

## ADR-032: New panels start with no default device
- **Status:** Accepted (legacy `shark` migration removed by ADR-044)
- **Decision:** Missing or factory-reset device registries initialize empty; operators add every physical device explicitly via **+ Add device**.

## ADR-033: Each panel owns a stable identity and independent setup domain
- **Status:** Accepted (two-panel soak gate open)
- **Decision:** Canonical `BLP-XXXXXXXXXXXX` derives from the 48-bit factory eFuse MAC; open setup AP uses `Bleep-Setup-XXXXX` (`WIFI:T:nopass;...`); missing mesh creates hardware-RNG keys; numeric DHCP IP is authoritative alongside `bleep.local`.

## ADR-034: Saved, bonded, logical-active, and linked capacity stay separate
- **Status:** Accepted (4-link coexistence gate open; scaled for high-stakes shoots)
- **Decision:** Full profile supports 24 `DeviceRecord`s, 16 NimBLE bonds, 12 logical active instances (`CONFIG_MAX_ACTIVE_INSTANCES=12`), 16 steps per scene (`CONFIG_MAX_SCENE_STEPS=16`, with compact `SceneStore` omitting deterministic generated Stop steps to preserve the 20 KiB NVS partition), and 4 physical BLE links (`CONFIG_BT_NIMBLE_MAX_CONNECTIONS=4`). Devices list paginates 6 per page above 6 records; `scrRun` switches to a 4x2 grid above 4 targets. **SDK constraint:** prebuilt Arduino-ESP32 ESP32-C3 `sdkconfig` leaves `CONFIG_MBEDTLS_CMAC_C` unset, so `CONFIG_BT_NIMBLE_CRYPTO_STACK_MBEDTLS=1` cannot be enabled without a custom ESP-IDF build.

## ADR-035: Compiled drivers are flash metadata until an instance is active
- **Status:** Accepted
- **Decision:** Static driver objects hold only immutable flash metadata and a tiny adapter shell — zero static client arrays, protocol buffers, or non-trivial namespace-scope constructors. Activation allocates sessions with `nothrow`, deactivation frees them, shared runtimes are reference-counted, Wi-Fi returns to `WIFI_OFF` when idle, and LVGL uses a 64 KiB heap pool.

## ADR-036: Action-camera families stay separate and protocol claims stay narrow
- **Status:** Experimental / Bounded (exact-model results verified; broader matrix open)
- **Decision:** `GoPro` (`10`), `Insta360` (`11`), `DJI Osmo` (`12`), `Sony Camera` (`13`), and `Phone Camera` (`14`) are separate catalog drivers (`ADR-049` adds `Insta360Mini = 15`). Peripheral-camera GATT services (`0xCE80`, `0x1812`) register together before peer connections (`camera_peripheral/gatt.cpp`). Model support stays strictly scoped to verified hardware.

## ADR-037: Panel-authored scenes generate Stop by default
- **Status:** Accepted (pre-v4 migration removed by ADR-044)
- **Decision:** `SceneStore` schema v4 defaults scenes to `Generated` Stop (reverse order + inverse commands, omitting absolute CCT/RGB looks, repeating self-inverting triggers/Press/Activate, keeping waits). **Customize Stop** forks into an editable `Custom` list; **Use generated Stop** reverts after confirmation.

## ADR-038: Aputure Light is the canonical Sidus-family driver identity
- **Status:** Accepted
- **Decision:** Consolidate Aputure/amaran under `DriverId::AputureLight = 6` (`Aputure Light`, `CONFIG_DRIVER_APUTURE_LIGHT`) and persist shared mesh data under NVS key `mesh`.

## ADR-039: Light controls and sequence looks are capability-driven and per target
- **Status:** Accepted (reconciled with ADR-041)
- **Decision:** Shared `light_control_ui` exposes only supported capabilities (`Aputure` CCT/tint/RGB, `X100` CCT, `X60RGB` CCT/RGB, `HA` power). Scenes add `SetLightCctAndOn` / `SetLightRgbAndOn` (**Set look + On**, defaulted to each light's last device-screen look when configured or `5600 K`, `50%`, neutral tint otherwise, with live debounced preview on edit).

## ADR-040: Ordinary Aputure controls must never expose mesh-wide power
- **Status:** Superseded by ADR-041 — historical safety lock before Studio Lighter unicast power payloads were restored.

## ADR-041: Restore captured Aputure per-node power and prohibit command-as-poll
- **Status:** Experimental (4-fixture unicast isolation gate open)
- **Decision:** Send all ordinary Aputure `TurnOn`/`TurnOff`/`SetLightCct`/`SetLightRgb` commands to `node->unicastAddress` (`Power On` -> `100 ms` -> look for compound commands; corrective `Power Off` `100 ms` after look edits **only** when the fixture's Off state is known via `powerConfirmed || powerOptimistic`, never when power state is unknown). Any new dispatch cancels pending followups for that instance, and outbound proxy PDUs are paced at `30 ms`. **Never** schedule `26 0E ... 0E` as polling (it is a group power-on command). Keep `0xC000` reserved for future explicit groups.

## ADR-042: Mesh creation and light selection are transactional
- **Status:** Accepted (two-panel physical selection gate open)
- **Decision:** Missing meshes generate and persist keys atomically. Aputure/Zhiyun Add Device collects up to 4 candidates, auto-selects 1 candidate after `750 ms` settling, shows the picker for 2–4 candidates, rolls back failed/cancelled provisioning cleanly, and verifies post-provision `0x1828` rediscovery via address or `k3(NetKey)` Network ID.

## ADR-043: GoPro power control uses wakeable sleep with confirmed transition
- **Status:** Accepted (MAX2 Sleep/wake verified; other models open)
- **Decision:** GoPro Sleep (`0x05`) immediately drops the BLE link after `02 05 00` and enters **Camera asleep** on disconnect. Wake reconnects using the `0x02F2` manufacturer-data `processorAwake` bit within a `30 s` window.

## ADR-044: Version 0.3.0 uses explicit ownership boundaries and current schemas only
- **Status:** Accepted
- **Decision:** Enforce current NVS schemas without legacy migrations (Device v2, Scene v4, Mesh v3, HA v1, PanelSettings v2 with v1 haptics read-only upgrade), split `DeviceConfiguration` / `ActiveInstancePool` / `SceneTargetLease` / `ProxyTransport` / `RecorderScreenController` / `DeviceUiHooks`, and opt into every driver explicitly in `platformio.ini`.

## ADR-045: Firmware updates are signed, dual-slot, and never checked at boot
- **Status:** Superseded by ADR-046 — dual `ota_0`/`ota_1` slots replaced by single large `ota_0` + fixed factory recovery.

## ADR-046: Firmware updates use fixed recovery and a post-Home startup check
- **Status:** Accepted (endurance/tamper/power-loss gates open; shoot-isolation addendum)
- **Decision:** Partition schema 2 (`recovery` `0x10000/0x100000`, `journal` `0x110000/0x10000`, `ota_0` `0x120000/0x2D0000`). Home renders first; automatic checks run only when `PanelSettings::autoUpdateCheck` is enabled, `>= 30 s` have elapsed since `noteUserActivity()`, heap meets `>= 56 KB` free / `>= 40 KB` largest block, and the panel is idle on Home (aborting immediately if `!runtimeIdle` during `Status::Connecting`; manual checks still override). Checks offload blocking DNS/TLS to a bounded worker task, free the global CA store on completion, coordinate Wi-Fi through `WifiArbiter`, prefer single-request `bleep-update.bundle`, verify ECDSA P-256 manifests (`development`/`stable`), hand off installs via CRC-protected recovery journal (`8 KiB` erase), enforce a 10 s main health gate, and route Factory Reset through verified stable download before erasing NVS.

## ADR-047: Wi-Fi credentials can be configured directly in Settings
- **Status:** Accepted (coexistence/cycle gate open)
- **Decision:** **Settings > Wi-Fi** keeps `WIFI_OFF` until explicit scan (16 strongest SSIDs, masked password prompt, DHCP verification, non-destructive replace, **Forget network** keeps HA config, Portal remains fallback for hidden SSIDs/HA).

## ADR-048: Signed releases update fixed recovery before normal main installation
- **Status:** Accepted (power-loss / multi-cycle gate open)
- **Decision:** On install consent, quiet main boots display-only to write & verify `bleep-recovery.bin` into `0x10000` before selecting recovery to install `ota_0`, avoiding a second full app slot.

## ADR-049: Insta360 GPS and Mini Remote modes are distinct catalog drivers over one runtime
- **Status:** Accepted (X6 Start/Stop & status panel check open)
- **Decision:** Expose `Insta360 GPS Remote` (`11`, `Insta360 Remote (Bleep)`, `01 02 00`) and `Insta360 Mini Remote` (`15`, exact `Insta360 Mini Remote`, `01 00 00`, `0x56 ... 13` shutdown ack) over one shared `0xCE80` runtime alternating disconnected pairing ads every 12 s when both need discovery.

---

## Open Decisions

- Reliable Aputure Light state readback and explicit capability-safe Groups (`ADR-007`).
- Remaining Tascam X8 battery/media frames, Sony RMT-P1BT capture, Canon Wi-Fi/CCAPI, and Deity PR4 protocol.
- Formal 7-day hardware battery-endurance and multi-panel soak sign-offs.
