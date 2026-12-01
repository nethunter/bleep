# Sony RMT-P1BT Camera BLE Protocol

Status: `Research` / `Blocked` — listed in `DriverCatalog` as `DriverId::SonyCamera` (`Sony Camera`), but pairing and control remain blocked pending controlled packet captures.  
Driver & Source: `src/devices/action_camera_research/{driver.h,ui.*}` (`ActionCameraResearchDriver` placeholder screen).

## 1. Public Research Summary

| Item | Research Value | Confidence |
| --- | --- | --- |
| Manufacturer / Company ID | Sony (`0x012D`) | `Research` (public RMT-P1BT docs) |
| Service UUID | `8000FF00-FF00-FFFF-FFFF-FFFFFFFFFFFF` (and `0xFF01`/`0xFF02` command/notify chars in public notes) | `Research` |
| Expected BLE Role | Camera-dependent pairing/central vs peripheral handshake | `Blocked` |

## 2. Why Implementation Is Blocked

No controlled Android/nRF capture of pairing, encryption/bonding, shutter
commands, or camera-reported state has been collected for a target Sony Alpha /
Cinema Line body. Opening `Sony Camera` in Ble(e)p displays an explicit
`CAPTURE REQUIRED` screen and commits no `DeviceRecord`.

## 3. Capture Needed to Unblock

Follow [../guides/capture-workflow.md](../guides/capture-workflow.md) with an
nRF52840 sniffer (or `adb bugreport` if using Sony Creators' App) covering:
1. camera Bluetooth remote pairing advertisement & SMP exchange;
2. movie record start/stop vs still shutter commands;
3. any camera-originated status notifications vs stateless toggle behavior; and
4. reconnect after camera sleep/power cycle.
