# Ble(e)p Documentation

**Ble(e)p** (**Bluetooth Low Energy Equipment Panel**; playfully *Bluetooth
Links Everything, Eventually, Probably*) is open firmware for a touch-first
studio equipment controller running on the ESP32-C3 CrowPanel 1.28-inch round
display.

## Documents

- [Owner's guide](manual/README.md) — user-facing manual source, PDF builder, and visual-QA workflow.
- [Architecture](architecture.md) — driver model, transports, runtime pool, UI shells, Portal, OTA, and persistence.
- [Device support](device-support.md) — master compatibility matrix, pairing rules, open gates, and driver checklist.
- [Protocol research](protocols/README.md) — wire specs (`devices/`), system protocols (`system/`), and RE guides (`guides/`).
- [Scenes](scenes.md) — ordered Start/Stop sequence model, waits, ownership, and planned extensions.
- [Decisions](decisions.md) — architectural decision record (`ADR-001`..`ADR-049`).
- [Implementation roadmap](implementation-roadmap.md) — phase status table and remaining open work.
- [Multi-Ble(e)p manufacturing](multi-bleep-manufacturing.md) — per-unit identity, coexistence, and factory QA gates.
- [Release & publishing](publishing.md) — stable release checklist, signing keys, and CI/OTA invariants.
- [Progress](progress.md) — current release status, latest build/test measurements, open gates, and recent sessions.

## Maintenance Discipline

Before implementing changes: read this index, [Decisions](decisions.md), and
[Progress](progress.md). Work one tranche at a time, keep protocol docs under
`docs/protocols/` synchronized with code, label unverified protocol behavior
`Research`, `Hypothesis`, or `Blocked`, and keep `docs/progress.md` concise
(live snapshot + rolling recent sessions; full history stays in Git).
