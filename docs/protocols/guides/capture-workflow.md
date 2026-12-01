# Android BLE Capture Workflow

Workflow for reverse-engineering a BLE device from two synchronized private
sources kept outside the repository:

1. a phone screen recording showing exact vendor-app actions; and
2. an Android Bluetooth HCI snoop log collected via `adb bugreport`.

## Evidence levels & confidence labels

Separate these observations throughout every investigation:

1. **BLE link:** central connected to peripheral or mesh proxy.
2. **ATT result:** GATT read/write completed or notification arrived.
3. **Protocol result:** decoded response correlates with request.
4. **Reported state:** independent read or status notification reports the value.
5. **Physical result:** hardware visibly or audibly acted.

A successful ATT write or protocol ACK never proves reported or physical state.
Record physical output separately unless clearly visible in the same recording.

- `Confirmed`: repeated capture-backed behavior with correlated state and, for physical commands, independent physical observation.
- `Research`: captured behavior whose limits or semantics remain incomplete.
- `Hypothesis`: proposed interpretation needing a discriminating capture.
- `Blocked`: missing evidence is named; implementation must not guess.

## Before capturing

Create a private workspace outside the repository (`chmod 700`) and record a
manifest before touching the vendor app (Capture ID, date/TZ, phone/Android
version, vendor app version, fixture model/FW/power, starting state, fixture
left-to-right order, add order, goal). Never store mesh keys, pairing keys,
credentials, serials, or stable addresses in public files.

Reduce radio noise:
- Enable **Bluetooth HCI snoop log** in Android Developer options and Do Not Disturb.
- Close unrelated BLE apps and disconnect unnecessary watches/audio devices.
- Charge battery fixtures; keep multiple fixtures in a fixed physical order.
- Capture discovery, pairing, provisioning, disconnect, and first reconnect in one uninterrupted session when possible (avoid destructive factory resets unless planned).

### Operator capture prompt

> Enable Bluetooth HCI snoop logging, then start screen recording before opening
> the vendor app. Show the device list, connect or add the named fixture, and
> wait ~3 seconds between every action. Use exact values (e.g. Off, On, 10/50/90%,
> low/mid/high CCT, R/G/B) rather than sweeping sliders. Show the app state
> after each action and note physical changes. Keep recording through disconnect
> and one reconnect, then stop recording and immediately run `adb bugreport`.

## Discriminating action sequence

Hold each state ~3 s, perform one tap or exact value entry, wait ~3 s, record
app-reported and physical results. Test boundary values plus one non-round value
to expose clamping or quantization. For state/reachability rules, run separate
passes: fixture-local physical changes, reconnect without state changes,
power-cycling one member while proxy stays up, and timeout/stale-state checks.

For mesh captures, record logical membership, add order, and which physical
fixture holds the Mesh Proxy connection separately. Capture group commands and
per-member commands in distinct windows.

## Collect bugreport & extract HCI log

```sh
CAPTURE_DIR="/private/tmp/bleep-capture-YYYYMMDD-HHMMSS"
mkdir -m 700 "$CAPTURE_DIR"
adb bugreport "$CAPTURE_DIR"
find "$CAPTURE_DIR" -type f -exec shasum -a 256 {} \;
```

Locate the actual rotated HCI log inside the archive (do not assume the newest
file holds the session):

```sh
unzip -l "$BUGREPORT_ZIP" | rg -i 'btsnoop|btsnooz|bluetooth.*/log|bluetooth.*snoop'
capinfos -a -e -c /private/path/to/btsnoop_hci.log
shasum -a 256 /private/path/to/btsnoop_hci.log
```

Retain only the SHA-256 hash and capture conditions in public docs — never the
private path.

## Correlate video & ATT traffic

Inspect video timing (`ffprobe`) as a hint, then anchor the video/HCI offset on
a sharp scan/connect/discovery burst (`btatt` filter in Wireshark) and verify it
against a second event near the end of the session.

```sh
tshark -r /private/path/to/btsnoop_hci.log -Y 'btatt' -T fields \
  -E header=y -E separator=/t -E occurrence=a \
  -e frame.number -e frame.time_epoch -e bthci_acl.chandle \
  -e bluetooth.src -e bluetooth.dst -e btatt.opcode -e btatt.handle \
  -e btatt.service_uuid16 -e btatt.service_uuid128 \
  -e btatt.characteristic_uuid16 -e btatt.characteristic_uuid128 \
  -e btatt.value
```

Build a private correlation table (`Video time | HCI frame/time | Handle | Direction | Action | ATT value | App result | Physical result`). Separate one-time init writes from commands, compare contrasting parameter values, and decrypt mesh traffic only offline with privately held keys.

## Active probing & handoff

1. Implement pure offline frame builders/decoders + golden-vector tests first.
2. Probe with a bounded host script that selects a product-qualified peer, replays init in order, defaults to read-only, gates state changes behind explicit flags, follows setters with readback, and restores starting state.
3. For camera-as-central protocols, emulate a BLE peripheral using [desktop-protocol-harness.md](desktop-protocol-harness.md).
4. Record findings in `docs/protocols/devices/<device>.md`, link from [../README.md](../README.md), and update [../../device-support.md](../../device-support.md) and [../../progress.md](../../progress.md). Check `git status --short` and `git diff --check` before committing.
