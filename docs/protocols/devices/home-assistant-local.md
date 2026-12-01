# Home Assistant Local Protocol (REST + WebSocket)

Status: `Experimental` (mixed-scene four-link BLE + Wi-Fi coexistence and accepted Start/Stop delivery hardware-verified; full domain/lifecycle coverage open).  
Driver & Source: `DriverId::HomeAssistant` (`src/devices/home_assistant/{protocol,client,driver}.*`, `src/core/home_assistant_config.*`, `src/portal_service.cpp`).  
Tests: `test/cases/device_protocol_cases.inc`, `test/cases/manager_scene_cases.inc`.

## 1. Provenance & Scope

Uses Home Assistant's documented local REST API and WebSocket API over
plaintext HTTP/WS on the studio LAN (default `http://homeassistant.local:8123`,
long-lived access token stored in `ha_config` NVS blob). TLS, OAuth, Home
Assistant Cloud, and exposing Ble(e)p devices back to HA are out of scope.

## 2. Supported Domains & Commands (`protocol.cpp`)

Up to `4` entities selected via the LAN Portal (`portal_service.cpp` queries
`GET /api/states` with `Authorization: Bearer <token>` during Portal entity
picker setup):

| Domain | Capabilities / Commands | HA Service |
| --- | --- | --- |
| `light` | `TurnOn`, `TurnOff` (power-only; shares `light_control_ui`) | `light.turn_on` / `light.turn_off` |
| `switch` | `TurnOn`, `TurnOff` | `switch.turn_on` / `switch.turn_off` |
| `input_boolean` | `TurnOn`, `TurnOff` (single context-sensitive toggle button) | `input_boolean.turn_on` / `input_boolean.turn_off` |
| `button` | `Press` (stateless) | `button.press` |
| `scene` | `Activate` (stateless) | `scene.turn_on` |
| `script` | `Activate` (stateless) | `script.turn_on` |

## 3. Connection, Auth & Event Lifecycle (`client.cpp`)

1. Join saved studio Wi-Fi (reusing `wifi_station_cache` BSSID/channel when valid; falls back to full scan on timeout) with Wi-Fi modem sleep enabled for BLE coexistence.
2. Connect WebSocket to `<host>:<port>/api/websocket`.
3. Receive `auth_required` -> send `{"type":"auth","access_token":"<token>"}` (`buildAuth`). `auth_invalid` tears down runtime.
4. On `auth_ok` -> send `subscribe_trigger` for `platform: "state"` across active `entity_id`s.
5. Once `subscribed_`, schedule initial `GET /api/states/<entity_id>` per entity (deferred if ESP32 free heap / largest block is below the safety threshold so BLE/Wi-Fi never OOMs; entity stays visibly `UNKNOWN` until confirmed).
6. **Command dispatch:** send `{"id":<id>,"type":"call_service","domain":"<d>","service":"<s>","target":{"entity_id":"<e>"}}` (`buildServiceCall`).

## 4. State Truthfulness & Safety Rules

- Successful `call_service` JSON `result` (`success: true`) completes command/scene delivery even when an idempotent command (e.g., turning On an already-On entity) emits no `state_changed` event; `unavailable` or missing entities remain blocked.
- Wi-Fi returns to `WIFI_OFF` when the last HA/network owner deactivates.
- **Security boundary:** plaintext HTTP/WS on trusted studio LAN only; tokens are write-only in Portal UI (never returned to browser).

## 5. Hardware Verification Gate

| Check | Status |
| --- | --- |
| 4-link BLE coexistence + accepted Start/Stop delivery in mixed scene | **Verified** |
| All 6 domains, token revocation/error recovery, and long-soak Wi-Fi/BLE churn | **Open** |
