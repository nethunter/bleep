# Multiple Ble(e)p Manufacturing & Coexistence

Specification for running multiple independently provisioned Ble(e)p panels in
the same room or on the same studio LAN without colliding identities, APs,
meshes, or state.

## Product Rules

- **Immutable unit ID:** derived from the ESP32-C3 48-bit factory eFuse MAC
  (not compiled in or stored in NVS). Canonical form: `BLP-XXXXXXXXXXXX`.
- **Setup AP (`Bleep-Setup-XXXXX`):** open SoftAP (`WIFI:T:nopass;S:...;;`, max
  1 client) using the trailing 5 hex chars as a display aid; canonical ID
  remains authoritative. Physically entered from Home, 10 min idle timeout.
- **Independent meshes:** each panel generates its own random Mesh Network Key
  and AppKey via ESP hardware RNG (never derived from MAC/unit ID). Factory
  Reset clears runtime config and mesh keys while preserving the eFuse unit ID.
- **Authoritative LAN URL:** panels still request `bleep.local` mDNS, but the
  numeric DHCP URL paired with `BLP-XXXXXXXXXXXX` on the panel is authoritative
  if mDNS collides.

## Implemented Coexistence Tranches (Software Complete)

1. **Stable panel identity (`src/core/panel_identity.*`):** reverses Arduino's
   little-endian `ESP.getEfuseMac()` bytes before formatting so suffixes use
   unique device tails; shown in About, Portal overview/handoff, and serial boot.
2. **Open uniquely named setup AP (`src/portal_service.cpp`):** open SoftAP,
   per-session mutation nonce, captive DNS/HTTP, `Cache-Control: no-store`,
   `X-Frame-Options: DENY`.
3. **Independent mesh creation (`src/core/mesh/mesh_initializer.*`):**
   transactional key generation and persistence before publishing; rejects
   foreign mesh proxy advertisements via `k3(NetKey)` check.
4. **Same-room light selection (`src/core/ble/onboarding_candidates.*`):**
   bounded 4-entry deduplicated candidate list keyed by `(address, addressType)`
   with weakest-RSSI replacement. Auto-selects a single settled candidate after
   `750 ms` (ADR-042) or presents a picker when 2–4 compatible factory-reset
   lights are nearby. Competing-panel provisioning loss rolls back cleanly.
5. **LAN & mDNS coexistence:** Portal UI and overview JSON include `unitId`
   alongside the numeric DHCP address; teardown on one panel never affects
   another.

## Manufacturing Flow

1. Flash the identical signed image to every unit (never bake per-unit keys/IDs).
2. Never clone full-flash images; erase NVS (`0x9000` / `0x5000` in
   `partitions/bleep_recovery.csv`) on new or refurbished units before first boot.
3. Record `BLP-XXXXXXXXXXXX` against enclosure/QC logs (QR codes may encode only
   the public unit ID, never secrets).
4. Verify open Portal SSID match, `192.168.4.1`, display, touch, haptics,
   battery/charging, Wi-Fi scan/join/teardown, BLE scan, and clean reboot
   (do not provision production lights during factory QA).
5. On refurbishment, run Factory Reset and separately reset previously
   provisioned fixtures.

## Open Hardware Acceptance Gate

A **two-panel same-room soak** remains open before declaring multi-panel
manufacturing ready: two panels + two factory-reset fixtures running simultaneous
open APs, LAN Portals, independent meshes, overlapping BLE scans, competing add
attempts, proxy fallback, reboots, and Factory Reset, recording heap/largest
block and failure counts.
