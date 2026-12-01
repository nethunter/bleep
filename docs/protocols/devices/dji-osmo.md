# DJI Osmo BLE Protocol

Status: `Confirmed` (bounded on DJI Osmo Action 5 Pro and DJI Osmo 360: first-pair 4-digit verification, explicit recording start/stop, and camera-originated status push). Reconnect, forget/re-pair, and multi-link coexistence remain open.  
Driver & Source: `DriverId::DjiOsmo` (`src/devices/dji_osmo/{protocol,state,client,driver}.*`).  
Tests: `test/cases/device_protocol_cases.inc`.

## 1. Provenance & Evidence

Derived from the published DJI Osmo Action / Osmo BLE binary protocol and
verified with golden-vector unit tests and physical panel sessions on Osmo
Action 5 Pro and Osmo 360.

## 2. BLE Role, Discovery & Pairing

- **Role:** Ble(e)p is BLE Central (`SecurityPolicy::None`, no SMP bond; DJI uses application-layer device ID + 4-digit pairing verification); camera is BLE Peripheral.
- **Discovery:** advertises service `0xFFF0`.
- **First pairing vs reconnect (`client.cpp:171-177`):** generates a random 4-digit verification code (`esp_random() % 10000`, shown on Ble(e)p and camera for operator confirmation) with `verificationMode = 1` when unpaired, or `verificationMode = 0` when already paired. `deviceId` is derived from `0xB1EE0000 | (instanceId & 0xFFFF)`.

## 3. GATT Service & Wire Framing

- **Service:** `0xFFF0`
- **Notify:** `0xFFF4` (copied in `8`-slot FreeRTOS queue, reassembled in `Client::consumeBytes`)
- **Write:** `0xFFF5` (Write Without Response)

### Binary Frame Envelope (`18..96` bytes)

```text
Offset  Size  Field
0       1     Magic 0xAA
1       2     Length (uint16_le & 0x03FF) = 14 + payloadLen + 4
3       1     commandType (0x00 req, 0x01 record req, 0x02 req/push, 0x20 response)
4       4     Zeroes
8       2     sequence (uint16_le)
10      2     CRC-16 over bytes[0..9] (poly 0xA001 reflected, init 0x3AA3)
12      1     commandSet (0x00 General, 0x1D Camera)
13      1     commandId
14      N     payload
14+N    4     CRC-32 over bytes[0..14+N-1] (poly 0xEDB88320 reflected, init 0x00003AA3)
```

## 4. Initialization & Session Lifecycle

1. Subscribe to `0xFFF4`.
2. Send `ConnectionRequest` (`cmdSet 0x00`, `cmdId 0x19`, `type 0x02`, 33-byte payload containing `deviceId`, local 6-byte MAC, `verificationMode`, `verificationCode`). Timeout: `30 s`.
3. Receive camera approval (`cmdSet 0x00, cmdId 0x19`, `(type & 0x20) == 0`, `payload[26] == 2`, `approved = (payload[27] == 0 && payload[28] == 0)`).
4. Send `ConnectionResponse` (`cmdSet 0x00, cmdId 0x19`, `type 0x20`, `deviceId`, `cameraNumber`).
5. After `100 ms`, subscribe to camera status (`cmdSet 0x1D, cmdId 0x05`, `type 0x00`, payload `03 14 00 00 00 00`, up to 3 attempts at `1000 ms` intervals) and mark protocol ready.

## 5. Commands, Status Push & Golden Vector

| Set / ID | Type | Payload / Decoding | Confidence |
| --- | --- | --- | --- |
| `0x00 / 0x19` | `0x02` / `0x20` | Connection handshake & verification | `Confirmed` |
| `0x1D / 0x05` | `0x00` | Status subscription `[0x03, 0x14, 0x00, 0x00, 0x00, 0x00]` | `Confirmed` |
| `0x1D / 0x03` | `0x01` | Record control `[0x00, 0x00, 0xFF, 0x33, start?0:1, 0,0,0,0]` (`payload[0] == 0` in `0x20` reply = accepted) | `Confirmed` |
| `0x1D / 0x02` | push | `payload[0]` = `cameraMode`, `payload[1]` = `cameraStatus`: `0x00/0x01/0x02` -> stopped; `0x03/0x05` -> recording unless `cameraMode` is `0x05` or `0x3F`; battery at `payload[payloadLen-1]` when `payloadLen >= 37` | `Confirmed` |

### Golden Connection Vector (`test_dji_osmo_protocol_matches_official_connection_vector`)

```text
aa 33 00 02 00 00 00 00 01 00 98 2f 00 19 78 56 34 12 06 38 34 56 78 9a bc 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 fe 1f 00 00 00 00 79 6c 66 7c
```

## 6. State Truthfulness & Hardware Gate

- Record command deadline (`5 s`) starts only after the GATT write succeeds; `statusConfirmed` becomes true only upon `0x1D/0x02` status push.
- **Verified (bounded):** Action 5 Pro & Osmo 360 first-pair verification, explicit Start/Stop, status subscription.
- **Open:** reconnect, forget/re-pair, and multi-link coexistence.
