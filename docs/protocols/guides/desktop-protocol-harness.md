# Desktop BLE Protocol Harnesses

Guide for validating a BLE protocol in a bounded desktop harness before
porting into firmware. This isolates protocol interpretation from ESP32 memory,
NimBLE callback ownership, coexistence, and UI bugs.

## Choose the BLE role first

Confirm connection initiator and ATT directions from the capture before choosing
a library (do not infer from product names):

| Target behavior | Desktop role | macOS approach | Reference in repo |
| --- | --- | --- | --- |
| Product advertises; app connects | Central / client | Bleak or CoreBluetooth central | `tools/gopro_lab/` |
| Product scans and connects to remote | Peripheral / GATT server | PyObjC `CBPeripheralManager` | `tools/insta360_lab/` |

Desktop OS stacks (including CoreBluetooth on macOS) control the public address,
advertisement layout, scan-response split, TX power insertion, and field
truncation. Use a raw-HCI-capable adapter or the panel whenever exact
over-the-air bytes (such as directed or wake beacons) are part of the protocol.

## Reference layout

Keep pure protocol code separate from transport callbacks:

```text
tools/<device>_lab/
  README.md          setup, safety, commands, platform limits
  protocol.py        constants, builders, validation, decoders (stdlib only)
  client.py|remote.py  Bleak central or CoreBluetooth peripheral + scenario runner
  test_protocol.py   sanitized golden-vector unit tests (included in CI via tools/run_protocol_labs.py)
```

For macOS peripheral harnesses (reference runtime: arm64 macOS, Python 3.14,
`pyobjc-framework-CoreBluetooth==12.2.1`):

```sh
python3 -m venv .venv-protocol-lab
"$PWD/.venv-protocol-lab/bin/python" -m pip install 'pyobjc-framework-CoreBluetooth==12.2.1'
```

On first run, grant Bluetooth permission to Terminal/Python.

## CoreBluetooth peripheral lifecycle

```text
manager poweredOn -> create CBMutableService & characteristics -> addService_
  -> didAddService -> startAdvertising_ -> central subscribe & writes
  -> updateValue_forCharacteristic_onSubscribedCentrals_ -> cleanup on exit
```

Key implementation rules:
- Declare characteristics in the **exact captured order** (`None` value for dynamic characteristics) and wait for `peripheralManager_didAddService_error_` before advertising.
- Retain characteristic objects for the process lifetime.
- Advance `NSRunLoop.currentRunLoop()` in short intervals; read interactive stdin on a daemon thread queue without calling CoreBluetooth directly.
- In `didReceiveWriteRequests_`: copy `NSData` to `bytes` immediately, log/decode outside presentation code, call `respondToRequest_withResult_` when a response is requested, and mutate confirmed state only when a strict decoder accepts the frame.
- `updateValue_forCharacteristic_onSubscribedCentrals_` returning `True` proves only host queue acceptance, not device execution.
- `peripheralManagerDidStartAdvertising_error_` proves only CoreBluetooth accepted the dictionary — verify actual over-the-air bytes with an independent sniffer when exact payloads matter.

## State gating, logging & privacy

- Derive state strictly from device-originated frames; reject unsafe commands (e.g., toggle Start/Stop) while state is unknown.
- Bound every automated cycle phase with explicit deadlines; abort on timeout without guessing.
- Write JSONL logs with monotonic timestamps to a private `0700` directory outside the repo (e.g. `/private/tmp`), make raw byte logging opt-in, hash captures before moving, and never commit identifiers or logs.

## Validation order

1. Map roles, services, characteristic properties, and directions from passive capture.
2. Implement pure builders/decoders + `test_protocol.py` golden tests.
3. Start harness and independently verify over-the-air advertising.
4. Wait past the captured init delay without sending commands; verify unsolicited vs query-driven state.
5. Exercise one safe command and require independent state confirmation.
6. Test reversible transitions and local hardware button updates to prove updates are true state.
7. Test shutdown, wake, or destructive commands only under explicit bounded scenarios.
8. Port confirmed behavior into firmware and compare traces at the protocol boundary.

See [../../tools/insta360_lab/README.md](../../../tools/insta360_lab/README.md)
and [../devices/insta360-remote.md](../devices/insta360-remote.md) for the
concrete Insta360 peripheral harness walkthrough.
