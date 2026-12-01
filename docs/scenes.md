# Scenes

On-device ordered automation sequences combining Ble(e)p-controlled equipment
across brands.

## Implemented Scene Model (`SceneStore` Schema v4)

- **Registry & storage:** `SceneRegistry` grows dynamically up to NVS / heap
  bounds (`SceneStore::kMaxBlobSize = 16 KiB`, `SCN1` v4, FNV-1a checksummed).
  Pre-v4 blobs are rejected rather than migrated.
- **Steps (`CONFIG_MAX_SCENE_STEPS = 8` per list):**
  - `Action`: `(targetId, CommandType, value0, value1, value2)` — e.g.,
    `RecordStart`, `RecordStop`, `RecordTrigger`, `TurnOn`, `TurnOff`, `Press`,
    `Activate`, `SetLightCctAndOn` (`kelvin`, `brightness`, `tintPermille`),
    `SetLightRgbAndOn` (`0xRRGGBB`, `brightness`).
  - `Wait`: millisecond duration (`0..60000 ms`, default `200 ms`).

## Generated vs Custom Stop (ADR-037)

New scenes default to `SceneStopMode::Generated`. Editing Start automatically
regenerates `stopSteps` by reversing `startSteps` order and mapping:
- `RecordStart` <-> `RecordStop`
- `TurnOn` / `SetLightCctAndOn` / `SetLightRgbAndOn` -> `TurnOff`
- `TurnOff` -> `TurnOn`
- `RecordTrigger`, `Press`, `Activate`, `Wait` -> repeated unchanged
- Pure `SetLightCct` / `SetLightRgb` -> omitted (no prior state saved)

**Customize Stop** forks the generated list into an editable `Custom` override;
**Use generated Stop** discards the override after confirmation. Look parameters
when adding a light to Start/Custom Stop default to the look last configured on
that light's device screen (falling back to `5600 K`, `50%`, neutral tint when
unset), and preview live after a short debounce when editing.

## Execution, Ownership & Failure Semantics (`SceneRunner`)

1. **Preparation:** Opening a scene acquires all distinct Start/Stop targets
   through `SceneTargetLease` concurrently — physical BLE targets ordered
   recorders -> lights -> cameras, and HA Wi-Fi either after physical targets or
   earlier when free heap (`>= 56 KB`, largest block `>= 40 KB`) permits.
   Repeated pairing rejection fails immediately as `Re-pair <device>`.
2. **Scene switching:** Moving directly between scenes transfers shared targets
   (and backing physical transport groups) without an ownerless gap; old-only
   targets release back to the retained pool first.
3. **Readiness & controls:** `Ready` requires every target connected and
   protocol-ready. Short hardware button press triggers the enabled Start/Stop
   action; long hold runs Back. Opening Settings releases ownership while idle,
   but never interrupts an active Start, armed state, Stop, or recoverable
   partial-Start failure.
4. **Partial failure & idempotent Stop:** If Start fails partway, Stop remains
   available and executes every Stop target (already-confirmed-stopped targets
   complete as idempotent no-ops), allowing cleanup and subsequent retry.
5. **Validation:** Capability-checked via `commandTraits`; deleting a device
   referenced by a scene is blocked in Devices and Portal (orphaned custom steps
   remain individually deletable in the editor).

## Portal Editing

LAN/AP Portal (`src/portal_scene_parser.*`) supports creating, renaming,
enabling/disabling, duplicating, reordering, and editing Start/Stop steps using
the same validation and revision conflict checks as the panel.

## Planned (Phase 6 Remaining Work)

- **Capability-safe Group targets (`ADR-007`)**
- **`Parallel` step execution**
- **Persistent execution journal (`ADR-008`)** for power-loss recovery and Stop-only-what-started rollback
- **Configuration import/export**
