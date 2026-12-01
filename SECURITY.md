# Security Policy

Ble(e)p is active pre-1.0 firmware and does not yet publish long-term supported
security branches.

## Reporting a Vulnerability

Please do not open a public issue for a vulnerability, leaked pairing material,
credential, or device identifier. Use GitHub's private **Security → Report a
vulnerability** flow in `nethunter/bleep`, including the affected revision,
reproduction steps, impact, and any suggested mitigation. If private reporting
is unavailable, open a public issue asking a maintainer to establish a private
channel without posting sensitive details.

Areas requiring particular care:

- BLE bonds, pairing identities, and Bluetooth Mesh keys (`AMSH` NVS store);
- Wi-Fi credentials and Home Assistant long-lived access tokens (`ha_config`);
- temporary open Portal AP (`Bleep-Setup-XXXXX`) and LAN HTTP endpoints;
- signed OTA firmware manifests, ECDSA P-256 verification, and recovery journal handling;
- malformed wireless frames and fixed-size queues.

Please allow maintainers time to reproduce and fix an issue before public
disclosure. Credit is given unless anonymity is requested.
