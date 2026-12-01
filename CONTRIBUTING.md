# Contributing to Ble(e)p

Ble(e)p grows one verified integration at a time. Device drivers, protocol
research, board support, UI improvements, tests, and documentation are welcome.

## Before You Start

Open an issue for substantial changes so protocol evidence, safety boundaries,
and roadmap scope align before code is written. Read first:

1. [`docs/README.md`](docs/README.md)
2. [`docs/decisions.md`](docs/decisions.md)
3. [`docs/progress.md`](docs/progress.md)
4. Relevant sections of [`docs/implementation-roadmap.md`](docs/implementation-roadmap.md) and [`docs/device-support.md`](docs/device-support.md)

Follow one roadmap phase or tranche at a time. Propose a new ADR instead of
silently reversing an accepted architectural decision.

## Development Setup & Local Verification

```sh
python3 -m venv .venv
./.venv/bin/python -m pip install -r requirements.txt
PLATFORMIO_CORE_DIR="$PWD/.platformio-core" ./.venv/bin/python -m platformio test -e native
PLATFORMIO_CORE_DIR="$PWD/.platformio-core" ./.venv/bin/python -m platformio run -e bleep
```

- C++17, two-space indentation; match the surrounding file and comment non-obvious intent/caveats.
- **Main-loop ownership:** NimBLE/Wi-Fi callbacks may only enqueue bounded raw bytes or flip flags; all parsing, state mutation, GATT writes, and LVGL calls run in `loop()`.
- **Checks:** run `native` tests for protocol/core/scene changes, build `bleep` (the full Montserrat profile; GitHub Actions owns Roboto and isolated driver profiles), and run `ui_sim` when changing UI layouts. If flashing a connected board, report exact hardware observations honestly.

## Adding a Device Driver

Place integrations under `src/devices/<device>/`, keeping protocol framing,
state reduction, transport client, driver adapter, and optional specialized UI
separate. Never present a GATT write or ACK as physical success without
device-originated state and hardware verification. See the
[driver checklist](docs/device-support.md#adding-a-future-driver).

## Protocol Research & Privacy

Follow the [Android capture workflow](docs/protocols/guides/capture-workflow.md)
(and [desktop harness guide](docs/protocols/guides/desktop-protocol-harness.md)
when prototyping on macOS). Never commit raw `.pcap`/`.pcapng`, HCI logs,
bugreports, keys, credentials, or private host paths. Commit only sanitized
golden vectors, SHA-256 hashes of private captures, and `Confirmed`/`Research`/
`Hypothesis`/`Blocked` labels in `docs/protocols/devices/<device>.md`.

## Pull Requests

Keep PRs scoped to one tranche and summarize: problem/behavior, evidence/issue,
builds/tests run, hardware verification and remaining gates, `ui_sim`
screenshots for UI edits, and updates to `docs/progress.md` and affected docs.
Contributions are accepted under the [Apache License 2.0](LICENSE) and
[`CODE_OF_CONDUCT.md`](CODE_OF_CONDUCT.md).
