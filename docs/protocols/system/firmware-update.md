# Signed Recovery-Based Firmware Update Protocol

Status: Implemented and live-verified on `bleep` + `bleep_recovery`; endurance, interruption, and multi-cycle acceptance gates remain open.  
Source: `src/firmware_update.{h,cpp}`, `src/firmware_update_keys.h`, `src/core/firmware_update_policy.{h,cpp}`, `src/core/recovery_journal.*`, `src/core/update_bundle.h`, `recovery/main.cpp`.  
Tools & Tests: `test/cases/firmware_update_cases.inc`, `scripts/{package_firmware_update,package_usb_migration,verify_firmware_update,check_ota_layout,test_firmware_update_tools}.py`.

## Discovery & Scheduling

- Boot opens Home first with Wi-Fi off. If saved Wi-Fi exists, `FirmwareUpdatePolicy` schedules one check 5 s after idle Home (`kStartupDelayMs = 5000`). Any foreground device/scene/Portal activity defers or cancels active HTTP checks without disconnecting equipment.
- Subsequent automatic checks require 10 continuous idle Home minutes (`kIdleDelayMs = 600000`). Success/no-update repeats every 24 h; network failures back off at 1, 6, then 24 h.
- **Settings > Firmware update** triggers an immediate check (with explicit **Disconnect & check** if equipment is active).
- Updater-owned Wi-Fi always returns to `WIFI_OFF` via two-phase teardown (`disconnect` followed by settle window).
- Release endpoints:
  - Stable (default): `https://github.com/nethunter/bleep/releases/latest/download/bleep-update.json` (and `.bundle` / `.sig`)
  - Development (opt-in): `https://github.com/nethunter/bleep/releases/download/latest/bleep-update.json`
- A newer signed release shows **Install now / Later** once per `release_sequence` (`Later` persists the dismissed sequence while leaving the update available in Settings).

## Canonical Manifest, Trust & Bundle

- **Manifest:** compact sorted UTF-8 JSON (`<= 1536` bytes, trailing newline) containing `schema`, `channel`, `release_sequence`, `version`, `commit`, `hardware`, `profile`, `partition_schema`, `recovery_schema`, `image_size`, `sha256`, `payload_url`, `recovery_sequence`, `recovery_image_size`, `recovery_sha256`, `recovery_payload_url`, and `key_id`.
- **Signature:** ECDSA P-256 over SHA-256 of the exact canonical manifest bytes. Separate embedded public keys and protected GitHub Environments exist for `development` and `stable`.
- **Bundle optimization (`bleep-update.bundle`):** manifest bytes + newline + base64 detached signature (`<= 1791` bytes total in `kManifestCapacity = 1792`), checked first to avoid a second `github.com` TLS handshake; falls back to `.json` + `.sig` on 404 and caches `bundleMissingThisCheck` per check.
- **Validation:** both main and recovery reject unknown `key_id`, mismatched channel/target, `partition_schema != 2`, `recovery_schema != 1`, unallowlisted URLs (GitHub/CDN redirect allowlist + bounded root bundle: DigiCert Global Root G2, USERTrust ECC, ISRG Root X1), replayed `release_sequence`, bad ESP image header, size mismatch, or SHA-256 mismatch.
- **ESP32-C3 TLS heap boundary:** Wi-Fi consumes ~46 KB heap and a `github.com` Sectigo P-384 TLS handshake takes ~55–75 KB (0–20 KB trough); checks require `>= 48 KB` free heap / `>= 36 KB` largest block (`8192` B recovery RX/TX buffers, `4096`/`2048` B check buffers).

## Partition Schema 2, Recovery Journal & Install Flow

| Region | Offset | Size | Notes |
| --- | ---: | ---: | --- |
| NVS | `0x9000` | `0x5000` | Preserved across updates and USB migration |
| OTA metadata | `0xE000` | `0x2000` | — |
| Factory recovery | `0x10000` | `0x100000` | Raw CI ceiling `0xF0000` |
| Recovery journal | `0x110000` | `0x10000` | Two alternating CRC-protected slots |
| Main `ota_0` | `0x120000` | `0x2D0000` | Raw CI ceiling `0x2C0000` |
| Coredump | `0x3F0000` | `0x10000` | — |

1. **Install confirmation:** cancels commands, releases retained links, journals the verified manifest + signature, selects `ota_0`, and restarts.
2. **Quiet-main recovery refresh:** before starting normal services, main renders a circular progress screen, downloads and verifies `bleep-recovery.bin` into `0x10000` (skipped if `recovery_sequence` already matches), and selects factory recovery only after validation succeeds. Failure returns to Firmware UI with **Retry update**.
3. **Recovery install of main:** recovery re-verifies the journaled request, downloads/hashes `bleep-update.bin` into `ota_0`, selects `ota_0`, and holds on **Update successful** until **Restart** is tapped.
4. **Health gate:** newly booted main marks itself valid after `10 s` (`kBootValidationMs`) of healthy operation and clears the journal; failed main rolls back to the updated recovery.
5. **Manual Recovery & Factory Reset:** 2 s hold writes `RecoveryModeRequested`; recovery enforces a 1.5 s boot touch guard + 300 ms continuous release before accepting taps. Factory Reset downloads/verifies latest stable into `ota_0`, erases NVS only after verification, and prompts **Restart**.
6. **USB migration bundle:** writes bootloader (`0x0000`), partition table (`0x8000`), blank OTA data (`0xE000`), recovery (`0x10000`), blank journal (`0x110000`), and main (`0x120000`) while leaving NVS untouched; blank journal + valid `ota_0` auto-boots main.
