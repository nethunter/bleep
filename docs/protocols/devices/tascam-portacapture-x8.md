# Tascam Portacapture X8 (AK-BT1) BLE Protocol

Status: `Confirmed` (bounded hardware verification: record start/stop, recorder-originated transition events, reconnect state restoration, and media-file creation in Manual Mixer mode).  
Driver & Source: `DriverId::TascamX8` (`src/devices/tascam_x8/{protocol,state,client,ble_match}.*`).  
Tests: `test/cases/device_protocol_cases.inc`.

## 1. Provenance & Evidence

| Source | Scope | SHA-256 |
| --- | --- | --- |
| `tascam_x8.pcapng` | nRF52840 capture: Portacapture Control app + X8/AK-BT1 start/stop (app & physical), inputs, modes | `115e77bcc91ca2c184439115df97ad0459ac8452018ce0e08bdde6568918fd51` |
| `tascam_x8_reconnect.pcapng` | Annotated reconnects while recording and stopped in Manual Mixer mode | `7d095c94a454827778f3ecc86778b70e2109269f2e47acd0383c997f019ec783` |

*(DIS metadata describes the AK-BT1 radio module: u-blox `ANNA-B1`, FW `4.0.0-004T`, SW `4.0.0-004`.)*

## 2. BLE Role, Discovery & Reconnect Behavior

- **Role:** Ble(e)p is BLE Central (`SecurityPolicy::None`, no SMP bond); AK-BT1 is BLE Peripheral.
- **Discovery (`ble_match.h`):** matches primary service `2456e1b9-26e2-8f83-e744-f34f01e9d701` (authoritative; live AK-BT1 units may advertise module name `ANNA-B1-BC5A07` instead of `Portacapture X8`), or exact name `Portacapture X8`.
- **Measured AK-BT1 reconnect cadence (2026-09-04, `ble_match.h:10-15`):** `kDirectAttemptsBeforeScan = 1`. Awake AK-BT1 accepts direct connect in `0.5–0.8 s` (advertises every `2–19 s`); a drowsy dongle rejects one direct poke with `10–30 s` silence, after which Ble(e)p scans continuously and connects on the next advertisement.

## 3. GATT Service & COBS Framing

- **Service:** `2456e1b9-26e2-8f83-e744-f34f01e9d701`
- **Data char (`0x0019`):** `2456e1b9-26e2-8f83-e744-f34f01e9d703` (Read / Write / Notify)
- **Session char (`0x001C`):** `2456e1b9-26e2-8f83-e744-f34f01e9d704` (Write / Notify)

Data channel frames use zero-delimited COBS (`00 <COBS(payload)> 00`, stream-reassembled across ATT notifications). Decoded payloads begin with ASCII `DR` (`44 52`) and have no checksum.

## 4. Initialization & Keepalive

1. Subscribe to both Data (`...d703`) and Session (`...d704`) notifications.
2. Write `FE` to Session char -> receive `10`.
3. Write the 13 COBS-encoded `DR` initial snapshot queries (`buildInitialization()`, packet 26202, `221` bytes total):
   `20 42 00 00`, `20 42 11 00`, `20 42 31 00`, `F0 41 32 00`, `20 42 20 10`, `20 42 20 05`, `20 42 21 00`, `20 42 22 00`, `20 42 26 00`, `20 42 20 13`, `03 41 1E 00`, `03 41 15 00`, `F0 41 00 02`.
4. Write `7F` to Session char every `6–8 s` as keepalive while connected.

## 5. Commands, State & Golden Vectors

| Direction | Meaning | Decoded Payload (`DR ...`) | Wire (COBS) | Confidence |
| --- | --- | --- | --- | --- |
| App -> X8 | Record Start | `44 52 10 41 00 0B 00..00` (14 B) | `00 05 44 52 10 41 02 0B 01..01 00` | `Confirmed` |
| App -> X8 | Record Stop | `44 52 10 41 00 08 00..00` (14 B) | `00 05 44 52 10 41 02 08 01..01 00` | `Confirmed` |
| X8 -> App | Start key press / release (+90–120 ms) | `44 52 20 20 24 <01|00> 00..00` (18 B) | `01` press confirms Recording; `00` release ignored | `Confirmed` |
| X8 -> App | Stop transition (`len >= 5`) | `44 52 10 20 08 00..00` (18 B) | `00 06 44 52 10 20 08 01..01 00` | `Confirmed` |
| X8 -> App | Transport state (incl. reconnect) | `44 52 20 20 00 <SS> 00..00` (18 B) | `SS=0x81` Recording; `0x10` Stopped; `0x82` transitional (ignored) | `Confirmed` |

## 6. State Truthfulness & Open Research

- ATT write response does **not** confirm recording; state updates only on `DR 20 20 24 01`, `DR 10 20 08`, or `DR 20 20 00 <0x81|0x10>` notifications.
- `44 52 30 41 0F 76 ...` triggers broad refreshes without a proven stable recording field and is not used as a state query.
- **Open (`Research`):** other Portacapture models, exact keepalive timeout, other FW versions, mixer/meter/media frames, and full-media/write-protect error frames.
