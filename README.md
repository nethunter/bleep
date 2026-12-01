<p align="center">
  <img src="assets/bleep_logo.png" alt="Ble(e)p" width="680">
</p>

<p align="center">
  Open, community-built control and automation for studio gear.
</p>

<p align="center">
  <a href="https://bleep.hml.tech">Website</a> ·
  <a href="docs/manual/manual.md">Owner's guide</a> ·
  <a href="docs/device-support.md">Device support</a> ·
  <a href="docs/architecture.md">Architecture</a>
</p>

# Ble(e)p

**Bluetooth Low Energy Equipment Panel** (*Bluetooth Links Everything,
Eventually, Probably*) is open firmware for a touch-first hardware remote that
controls cameras, lights, audio recorders, motion sliders, and local Home
Assistant entities from one round 240x240 ESP32-C3 panel.

Started on the [Hacking Modern Life YouTube channel](https://www.youtube.com/@hml)
as an iFootage Shark Nano II remote, Ble(e)p is built around local-first
operation, neutral boot (radios off until needed), honest device-originated
state (never equating a BLE ACK with physical action), and isolated,
evidence-backed drivers.

## Capabilities

- **Device control & pairing:** Up to 24 saved records (`+ Add device` commits
  only after protocol readiness), 16 NimBLE bonds, 12 active logical instances,
  and 4 concurrent physical BLE transport groups over one lazy NimBLE host with
  priority-aware LRU retention.
- **Supported & experimental gear:** iFootage Shark Nano II, Canon EOS R6 Mark
  II/III (BR-E1 Trigger & Smartphone BLE), GoPro MAX2 (incl. Sleep/wake),
  Insta360 GPS & Mini Remote, DJI Osmo Action 5 Pro / 360, Phone Camera HID,
  Tascam Portacapture X8 (AK-BT1), Aputure/amaran Sidus Mesh, Zhiyun MOLUS
  X100/X60RGB (shared gateway), and local Home Assistant (REST/WebSocket). See
  [device support](docs/device-support.md) for exact models and open hardware
  gates.
- **Scenes & on-set shoot safety:** Up to 16 steps per scene with parallel step
  waves, automatic reverse/inverse Stop (or Custom Stop overrides), best-effort
  Stop with a per-step execution ledger, full-bezel red/amber tally ring and
  `MM:SS` take timer, distinct rolling/stopped/drop haptics, Quick Roll from
  Home, warm scene switching, accidental-cut/leave guards, optional Cut Guard,
  and a 4x2 target grid for 5–8+ devices.
- **Portal & Settings:** Physically entered open setup AP (`Bleep-Setup-XXXXX`
  with captive DNS/HTTP) and async-join LAN Portal with Pre-Flight checks and
  redacted JSON Backup/Import; on-panel **Settings > Wi-Fi**, Cut Guard, Auto
  Update toggle, opt-in Screen Auto-Off, About, sanitized System Info (incl.
  reset reason & NVS usage), BM8563 RTC time cache, I2C bus recovery, and Task
  Watchdog protection.
- **Signed OTA & Recovery:** Schema-2 partitioning with fixed factory recovery,
  ECDSA P-256 signed manifests (`stable` default, `development` opt-in),
  post-Home update checks, quiet-main recovery refresh, and verified Factory
  Reset.

## Hardware

Target board: **Elecrow CrowPanel ESP32-C3 1.28-inch round display** (`240x240`
GC9A01 LCD, CST816D touch, PI4IOE5V6408 I/O expander, onboard vibration motor,
optional active-low button on GPIO 1, SPDT power switch; no built-in battery
voltage ADC). See [hardware/README.md](hardware/README.md) for enclosure files,
BOM, 1N5819 D1 battery-path replacement, and USB recovery migration.

| Function | GPIO / Address |
| --- | --- |
| LCD DC / CS / SCK / MOSI | GPIO 2 / 10 / 6 / 7 |
| I2C SDA / SCL | GPIO 4 / 5 |
| Touch interrupt / External button | GPIO 0 / GPIO 1 (active low) |
| Vibration motor | I/O expander P0 |
| I/O expander / CST816D touch / BM8563 RTC | I2C `0x43` / `0x15` / `0x51` |

**Controls:** Touch drives all UI flows; on GPIO 1, short press triggers the
screen's primary action, a `700 ms` hold navigates Back/cancels, and a `2 s`
hold unwinds directly to Home.

## Build, Test & Simulator

Requires Python 3 and PlatformIO (full Montserrat `bleep` is the standard local
build; GitHub Actions verifies Roboto and isolated driver profiles):

```sh
python3 -m venv .venv
./.venv/bin/python -m pip install -r requirements.txt

# Native C++ unit tests
PLATFORMIO_CORE_DIR="$PWD/.platformio-core" ./.venv/bin/python -m platformio test -e native

# Build & flash firmware (ota_0 at 0x120000)
PLATFORMIO_CORE_DIR="$PWD/.platformio-core" ./.venv/bin/python -m platformio run -e bleep
PLATFORMIO_CORE_DIR="$PWD/.platformio-core" ./.venv/bin/python -m platformio run -e bleep -t upload

# Desktop 240x240 LVGL simulator (writes PNGs to sim/screenshots/)
PLATFORMIO_CORE_DIR="$PWD/.platformio-core" ./.venv/bin/python -m platformio run -e ui_sim
.pio/build/ui_sim/program
```

*(Panels on older single-slot layouts need the one-time NVS-preserving USB
migration bundle first; see [hardware/README.md](hardware/README.md#one-time-recovery-firmware-migration).)*

## Repository Layout

| Path | Purpose |
| --- | --- |
| `src/core/` | Driver catalog, registries, `DeviceManager`, scene engine, BLE central, Mesh core |
| `src/devices/` | Per-device protocols, state reducers, clients, drivers, and specialized UIs |
| `src/ui/`, `src/ui.*`, `src/scene_ui.*` | Home, Devices, Scenes, shared UI shells, and Settings |
| `src/portal_service.*`, `src/firmware_update.*`, `recovery/` | AP/LAN Portal, signed OTA client, and fixed recovery installer |
| `test/`, `sim/` | Host unit tests (`-e native`) and desktop LVGL simulator (`-e ui_sim`) |
| `scripts/`, `tools/` | OTA packaging/layout/artifact checks, asset generators, protocol lab harnesses |
| `docs/`, `hardware/`, `website/` | Architecture/specs/owner's guide, CAD/packaging, and [bleep.hml.tech](https://bleep.hml.tech) |

## Contributing, Safety & License

- **Roadmap & contributing:** See [docs/implementation-roadmap.md](docs/implementation-roadmap.md),
  [CONTRIBUTING.md](CONTRIBUTING.md), and [docs/protocols/guides/capture-workflow.md](docs/protocols/guides/capture-workflow.md)
  (never commit raw packet captures or identifiers).
- **Safety:** Firmware moves motorized hardware and starts/stops real
  recordings — test safely and confirm physical behavior.
- **Trademarks:** Independent community project; not affiliated with or endorsed
  by iFootage, Canon, GoPro, Insta360, DJI, Sony, Tascam, Aputure, amaran,
  Zhiyun, Deity, Espressif, or Elecrow.
- **License:** [Apache License 2.0](LICENSE).
