# AGENTS.md

Guidance for AI coding agents working in this repository.

## Overview

**Ble(e)p** (**Bluetooth Low Energy Equipment Panel**) is firmware for a
touch-first studio controller running on an **ESP32-C3 CrowPanel 1.28"** round
display (240x240 GC9A01 LCD + CST816D touch) using Arduino-ESP32,
NimBLE-Arduino, LVGL 8.x, and LovyanGFX. `README.md` summarizes user-visible
features; `docs/` holds architecture, decisions, device support, protocol
specs, roadmap, and live progress.

## Repository Layout

| Path | Responsibility |
| --- | --- |
| `src/core/` | Compile-time driver catalog, registries, `DeviceManager`, `ActiveInstancePool`, scene engine, shared BLE central (`ble/`), shared Mesh core (`mesh/`), and settings/OTA policies. |
| `src/devices/<device>/` | Per-driver protocol framing, state reducer, transport client, `DeviceDriver` adapter, and optional UI. |
| `src/ui/`, `src/ui.*`, `src/scene_ui.*` | Home, Devices, Scenes, shared light/recorder/pairing/picker shells, round-page helpers, and overlays. |
| `src/portal_service.*`, `src/firmware_update.*`, `src/main.cpp` | Temporary AP/LAN Portal, signed OTA client, display/touch/I2C/button bring-up, and Arduino `loop()`. |
| `recovery/` | Fixed recovery application (`ota_0` signed installer & Factory Reset). |
| `test/` | PlatformIO native tests (`-e native`) for protocol, state, mesh, registry, scene, and BLE logic. |
| `sim/` | Desktop LVGL simulator (`-e ui_sim`) capturing 240x240 PNG screenshots. |
| `scripts/`, `tools/` | OTA signing/layout/artifact checks, asset generators, and Python protocol lab harnesses. |
| `assets/`, `src/assets/`, `src/fonts/` | Source PNGs, generated LVGL icon/logo C arrays, and embedded Roboto UI fonts. |
| `docs/`, `hardware/`, `website/` | Architecture/protocol/manual docs, CAD/enclosure/packaging files, and static marketing site. |

## Documentation & Roadmap Discipline

Before planning or editing:

1. Read `docs/README.md`, `docs/decisions.md`, and `docs/progress.md`.
2. Read relevant sections of `docs/architecture.md`, `docs/device-support.md`, and `docs/implementation-roadmap.md`.

While building:

- Work within one phase or explicitly documented tranche at a time; treat completion gates as requirements, not suggestions.
- Preserve dormant configuration records for omitted drivers and keep compiled drivers separate from persistent runtime instances.
- **ADR-035 dormant-driver rule:** keep only immutable flash metadata and a tiny adapter shell in static driver objects; allocate sessions with checked `nothrow` on activation, release on deactivation, reference-count shared runtimes, and return Wi-Fi to `WIFI_OFF` when the last owner exits.
- Never silently contradict accepted ADRs (main-loop ownership, Home-first boot, on-demand connections, compile-time driver selection, dedicated Portal); add a new ADR if changing a decision.
- Label unverified protocol claims `Research`, `Hypothesis`, or `Blocked`. Sync protocol specs under `docs/protocols/` (`devices/`, `system/`, `guides/`) and `docs/protocols/README.md` in the same tranche as code changes.
- Follow [docs/protocols/guides/capture-workflow.md](docs/protocols/guides/capture-workflow.md) for reverse engineering; never commit raw captures, bugreports, identifiers, keys, or private host paths.
- Keep `docs/progress.md` concise as a **live status/measurements/gates snapshot** with at most the latest 5 session summaries (older history stays in Git). Update `README.md` when user-visible behavior changes.
- **Manual restriction:** do **not** edit `docs/manual/manual.md` or rebuild `docs/manual/bleep-instruction-manual.pdf` unless the user explicitly asks for a manual update, adds a supported device (coordinated update across website, manual, and `docs/device-support.md`), or cuts a stable release. When updating the manual, follow [docs/manual/README.md](docs/manual/README.md) (audit since last manual/PDF commit, Humanizer pass, rebuild, copy to `website/downloads/`, render & inspect all pages, rebase onto `main`, and merge `--no-ff`).
- **Stable releases:** follow the complete checklist in [docs/publishing.md](docs/publishing.md) (tag-to-HEAD changelog, `custom_firmware_version` bump, full owner's-guide + `hardware/packaging/` pocket-guide refresh, rebase/merge `--no-ff`, immutable tag, non-prerelease GitHub Release, and waiting for the protected `stable` workflow to succeed).

## Coding & Safety Conventions

- C++17, two-space indentation, `namespace`-scoped code matching the file's style. Keep comments focused on non-obvious intent, trade-offs, and hardware/protocol caveats.
- **Threading rule (critical):** NimBLE and Wi-Fi callbacks may only enqueue raw bytes or flip flags. All parsing, state mutation, GATT writes, and **all LVGL access** happen from `loop()`.
- **Round-panel UI:** verify text fits its widget and clears the circular bezel; set fonts and colors explicitly.
- **Hardware safety:** movement, delete, standby/start, and go-to commands actuate real hardware. Confirm with device-originated state and physical observation, never GATT ACKs alone.

## Build, Test, Flash & Git Policy

After any code change:

- Run native tests when host-testable logic changes:
  ```sh
  PLATFORMIO_CORE_DIR="$PWD/.platformio-core" ./.venv/bin/python -m platformio test -e native
  ```
- Locally build **only** `bleep` (the full Montserrat profile; GitHub Actions verifies Roboto and isolated driver profiles):
  ```sh
  PLATFORMIO_CORE_DIR="$PWD/.platformio-core" ./.venv/bin/python -m platformio run -e bleep
  ```
- For UI layout changes, build and run `ui_sim` first (`LV_COLOR_16_SWAP=0`, 64 KiB LVGL heap matching target; inspect PNGs in `sim/screenshots/`):
  ```sh
  PLATFORMIO_CORE_DIR="$PWD/.platformio-core" ./.venv/bin/python -m platformio run -e ui_sim
  .pio/build/ui_sim/program
  ```
- **Flashing:** in the main checkout, attempt `PLATFORMIO_CORE_DIR="$PWD/.platformio-core" ./.venv/bin/python -m platformio run -e bleep -t upload` and report the exact result (never guess another port if the board is unplugged/busy; do not block on `device monitor` unless asked). In a Git worktree, ask explicit user approval before flashing.
- **Git history:** keep feature branches linear — rebase onto current `main`, then merge from `main` with `git merge --no-ff <feature-branch>`.
