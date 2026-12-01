# Phone Camera BLE HID Shutter Protocol

Status: `Confirmed` (Google Pixel 9 bonded reconnect, standalone shutter, and mixed-scene shutter); other iOS/Android phones remain `Experimental` candidates.  
Driver & Source: `DriverId::PhoneCamera` (`src/devices/phone_camera/{driver.*,state.h,ui.*}`, `src/devices/camera_peripheral/gatt.cpp`).  
Tests: `test/cases/ble_cases.inc`, `test/cases/device_protocol_cases.inc`.

## 1. Provenance & Evidence

Standard Bluetooth SIG HOGP (HID over GATT Profile) Consumer Control volume-up
shutter convention, verified on Ble(e)p hardware against a Google Pixel 9.

## 2. BLE Role, Discovery & Pairing

- **Role:** Ble(e)p is BLE Peripheral (`NimBLEServer`); the phone is BLE Central.
- **Advertising (`phone_camera/driver.cpp:63-65`):**
  - Local name: `Ble(e)p Shutter`
  - Service UUID: `0x1812` (HID)
  - Appearance: `0x03C0` (Generic HID)
  - Directed/peer filter via `PeripheralDispatcher` when paired; `NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT)`, bonding + MITM/SC flags `(true, false, true)`.
- **Security:** phone initiates connection -> Ble(e)p calls `NimBLEDevice::startSecurity(connHandle)` -> paired/bonded identity address persisted in `DeviceRecord`.

## 3. GATT Profile (`camera_peripheral/gatt.cpp`)

Shared `ensureCameraHid()` configures `NimBLEHIDDevice`:
- Manufacturer: `"Ble(e)p"`, PnP ID: `(0x02, 0x1209, 0x0001, 0x0001)`, HID Info `(0x00, 0x01)`, Battery Level `100`.
- Input Report ID `1` notification characteristic (`gPhoneInput`).
- **Consumer Control Report Map (`kConsumerReportMap`, 26 bytes):**

```text
05 0C  Usage Page (Consumer)
09 01  Usage (Consumer Control)
A1 01  Collection (Application)
85 01    Report ID (1)
15 00    Logical Minimum (0)
25 01    Logical Maximum (1)
75 01    Report Size (1)
95 01    Report Count (1)
09 E9    Usage (Volume Increment / Volume Up)
81 06    Input (Data, Var, Rel)
75 07    Report Size (7)
95 01    Report Count (1)
81 03    Input (Const, Var, Abs)
C0     End Collection
```

## 4. Shutter Trigger Sequence

On `CommandType::RecordTrigger`:
1. Notify Report ID `1` payload `[0x01]` (Volume Up pressed).
2. Wait `120 ms` (`kReleaseDelayMs = 120`) in `loop()`.
3. Notify Report ID `1` payload `[0x00]` (Volume Up released).

## 5. State Truthfulness & Hardware Gate

- **Stateless toggle:** HID provides no camera state readback (`RecordTrigger` only; phone Camera app must be open and configured to trigger shutter/record on Volume Up).
- **Verified:** Google Pixel 9 bonded reconnect and mixed-scene shutter.
- **Open:** iPhone, Samsung Galaxy, OnePlus, Xiaomi/Redmi, and multi-phone switching.
