# GoPro Open GoPro BLE Protocol

Status: `Confirmed` (GoPro MAX2: bonded pairing, Hardware Info readiness, Encoding state, explicit Start/Stop, Sleep, physical wake, and return to Ready); other GoPro models remain untested.  
Driver & Source: `DriverId::GoPro` (`src/devices/gopro/{protocol,state,client,ble_match}.*`).  
Tests & Lab: `test/cases/device_protocol_cases.inc`, `tools/gopro_lab/{protocol,client,test_protocol}.py`.

## 1. Provenance & Evidence

| Source | Scope | SHA-256 / Ref |
| --- | --- | --- |
| Open GoPro BLE documentation | GATT UUIDs, packet framing, Hardware Info, Status 10, Sleep | <https://gopro.github.io/OpenGoPro/docs/ble/> |
| `tools/gopro_lab/` status-only transcript (MAX2) | Hardware Info readiness + Encoding status registration | `e8acca3510a4fac42e2ad37653184b7b309de0cf2ddfb88799af344084a0011f` |
| `tools/gopro_lab/` bounded 5 s cycle (MAX2) | Shutter On/Off + independent `0x93` Encoding transitions + operator physical confirm | `adeacdd3904a85df92909b7b9f839803fc92271a98996c030c72a53e203bac5c` |

## 2. BLE Role, Discovery & Wake Bit

- **Role:** Ble(e)p is BLE Central (`SecurityPolicy` bonded); camera is BLE Peripheral.
- **Discovery (`ble_match.h`):** matches advertised service `0xFEA6`.
- **Wake processor-state bit (`processorAwake`):** inspects AD type `0xFF` with company ID `0x02F2` (`F2 02`), schema `2` or `3`; `(data[3] & 0x01) != 0` indicates the camera processor is awake (vs low-power sleep wake phase).
- **Controller label:** GoPro displays third-party BLE centrals (macOS Bleak and ESP32 `Ble(e)p`) as `...`; expected camera behavior.

## 3. GATT & Packet Framing

| Purpose | Write UUID | Notify UUID |
| --- | --- | --- |
| Command | `B5F90072-AA8D-11E3-9046-0002A5D5C51B` | `B5F90073-AA8D-11E3-9046-0002A5D5C51B` |
| Query | `B5F90076-AA8D-11E3-9046-0002A5D5C51B` | `B5F90077-AA8D-11E3-9046-0002A5D5C51B` |

`PacketAccumulator` reassembles Open GoPro General (`headerType 0`, 5-bit len), 13-bit Extended (`headerType 1`), 16-bit Extended (`headerType 2`), and Continuation (`bit 7 = 1`, 4-bit counter) packets up to `128` bytes.

## 4. Initialization & Sleep/Wake Lifecycle

1. Subscribe to `GP-0073` and `GP-0077` after every connection (GoPro does not cache CCCDs).
2. On first unpaired connection, send **Set Pairing State**: `03 17 01 01` (skipped on bonded reconnects).
3. Poll **Get Hardware Info** (`01 3C`) up to `20 s` until response starts with `3C 00`.
4. Register **Encoding (Status 10)**: try 1-byte ID `02 53 0A` (fallback 2-byte ID `03 56 00 0A` if rejected), wait for `05 53 00 0A 01 <00|01>`.
5. **Sleep & wake:** send `01 05`, wait for `02 05 00`, then **immediately disconnect** (keeping a BLE connection open wakes GoPro back up). Wait for GAP disconnect before showing **Camera asleep**. To wake (within GoPro's 8-hour BLE sleep window), reconnect for a short wake link when `processorAwake == false`, then wait for an awake advertisement (`processorAwake == true`) and run normal init within a `30 s` budget.

## 5. Commands, Queries & Golden Vectors

```text
Set Pairing State (first pair): 03 17 01 01
Get Hardware Info:              01 3C          -> fragmented 3C 00 ...
Register Encoding (1B / 2B):    02 53 0A       / 03 56 00 0A   -> 05 53 00 0A 01 <00|01>
Get Encoding (1B / 2B):         02 13 0A       / 03 16 00 0A
Shutter On:                     03 01 01 01    -> reply 02 01 00; notify 05 93 00 0A 01 01
Shutter Off:                    03 01 01 00    -> reply 02 01 00; notify 05 93 00 0A 01 00
Sleep:                          01 05          -> reply 02 05 00 (then disconnect)
```

*(2-byte status notifications use `0x96` in place of `0x93`.)*

## 6. State Truthfulness & Safety Rules

- `02 01 00` means command accepted, **not** recording started/stopped. Only Encoding status (`0x53`/`0x93`/`0x96`, ID `0x0A`) confirms state.
- Pending Start/Stop ignores stale opposite-value notifications and polls `02 13 0A` until the target state arrives or a `10 s` deadline expires (setting state to `Unknown`).
- Repeated Start while confirmed Recording (or Stop while confirmed Idle) is an idempotent no-op success.

## 7. Hardware Verification Gate

| Check | Status |
| --- | --- |
| GoPro MAX2: pair, initial Encoding, explicit Start/Stop, Sleep, wake, Ready | **Confirmed** |
| Local camera-button sync check, forget/re-pair, multi-GoPro, 4-link coexistence, other GoPro models | **Open** |
