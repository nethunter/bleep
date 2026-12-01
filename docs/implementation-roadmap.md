# Implementation Roadmap

Tracks the current status of Ble(e)p's implementation phases and the hardware
or feature gates that remain open.

## Phase Status Summary

| Phase | Scope | Software Status | Hardware / Release Gate |
| --- | --- | --- | --- |
| **0** | Baseline iFootage Shark Nano II remote | **Done** | Verified |
| **1** | Coexistence, Portal, & multi-panel identity spikes | **Done** | Two-panel same-room soak open |
| **2** | Compile-time driver catalog & core framework (`ADR-035`, `ADR-044`) | **Done** | Profile isolation & endurance checks ongoing |
| **3** | Home, 24-record registry, Portal, Settings (`ADR-047`) | **Done** (Groups deferred) | Captive-portal OS matrix & Settings cycle soak open |
| **4** | Aputure / amaran Sidus Mesh (`4`) & Zhiyun MOLUS (`4b`) | **Done** | Unicast 4-fixture isolation, Pano/MT Pro/X100-X60 multi-member & soak open |
| **5** | Canon BR-E1, Canon Smart BLE, & Action Cameras (`ADR-036`, `ADR-049`) | **Done** (Canon CCAPI & Sony blocked) | Camera coexistence, forget/re-pair, X6 Start/Stop, broader models open |
| **6** | Scene engine (Start/generated-Stop, waits, concurrent prep) | **Done (v1)** (`Parallel`, `Groups`, journal planned) | Mixed-scene long soak |
| **7** | Universal round-panel UI & shared shells | **Done** | `ui_sim` verified per change |
| **8** | Audio recorders (Tascam X8) | **Done (bounded)** (Deity PR4 unstarted) | Battery/media frames & Deity research open |
| **9** | Signed OTA, fixed recovery (`ADR-046`/`048`), & release hardening | **Done (software)** | Power-loss, tamper, 10-cycle OTA, & 7-day battery endurance open |
| **Site** | Static marketing website (`website/`, `bleep.hml.tech`) | **Done** | Live |

---

## Remaining Open Work

### Open Hardware & Endurance Gates (Current Priority)
1. **Battery endurance (`ADR-025`):** 7-day powered run on a 1N5819-protected board monitoring diode thermal stability, scan/connect latency, and mixed BLE/HA concurrency.
2. **Multi-panel coexistence (`docs/multi-bleep-manufacturing.md`):** two panels + two factory-reset lights running simultaneous open APs, LAN Portals, independent meshes, overlapping BLE scans, competing provisioning, and Factory Reset.
3. **Lighting gates:** 4-fixture Aputure unicast isolation, Pano 60c/120c + MT Pro `000F5-` UUID discriminator, 2nd same-model Zhiyun selector allocation, and 2-hour mixed mesh soak.
4. **Camera & Portal gates:** Insta360 X6 Start/Stop/status panel run + X5 wake address-routing recheck; GoPro/DJI/Canon forget/re-pair & 4-link coexistence; iPhone/Galaxy/Android captive-portal OS matrix.
5. **OTA & HA gates (`ADR-023`, `ADR-046`, `ADR-048`):** interrupted recovery-refresh power-loss test, tamper rejection on target, 10-cycle OTA & HA teardown heap-recovery verification.

### Deferred Software Features
- **Groups (`Phase 3` / `ADR-007`):** capability-safe device groups (unlocking the disabled Home `Groups` tile) and explicit Aputure `0xC000` group actions.
- **Scene Engine v2 (`Phase 6`):** `Parallel` step execution, `Groups` targets, persistent execution journal (`ADR-008`), and Portal import/export.
- **New Drivers & Transports:**
  - **Canon Wi-Fi/CCAPI (`ADR-015`):** unblocked once camera DHCP/HTTP/CCAPI traffic is captured.
  - **Sony Camera (`ADR-036`):** unblocked once RMT-P1BT peripheral captures are collected.
  - **Deity PR4 (`Phase 8`):** protocol research not yet started.
  - **ESP-IDF Kconfig (`ADR-002`):** replace PlatformIO `CONFIG_DRIVER_*` flags when migrating to Arduino-as-component.
