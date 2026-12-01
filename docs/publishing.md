# Release & Signing Runbook

A stable release is a coordinated tranche verified through immutable Git tags
and the approval-protected `stable` workflow.

## Stable Release Checklist

1. **Establish the release range:** fetch `origin` and confirm the most recent
   stable Git tag resolves to the commit published on GitHub Releases. Audit the
   full Git diff from that tag to `HEAD` for user-visible changes, compatibility,
   setup/migration steps, safety, fixes, and known limitations. Repair any
   missing tag gap before choosing a version.
2. **Bump version (`platformio.ini`):** update `custom_firmware_version`
   (next minor for backwards-compatible changes; next major only for massive
   breaking changes). The release tag must match `custom_firmware_version`
   exactly (release workflows reject mismatched tags).
3. **Refresh both manuals:**
   - **Full owner's guide (`docs/manual/`):** follow [manual/README.md](manual/README.md)
     (audit from last manual/PDF commit, apply Humanizer, rebuild PDF, copy to
     `website/downloads/bleep-instruction-manual.pdf`, verify matching
     checksums, render and visually inspect all pages).
   - **Package-insert pocket guide (`hardware/packaging/`):** update
     [generate_pocket_guide.py](../hardware/packaging/generate_pocket_guide.py),
     regenerate `bleep-pocket-guide-2up.pdf`, and render/inspect both duplex
     pages for alignment, panel order, and scale.
4. **Verify & merge:** run `native` tests, `check_repository_artifacts.py`,
   manual/insert visual inspections, and the full Montserrat `bleep` build.
   Record exact release range, version rationale, checks, and open limitations
   in [progress.md](progress.md). Rebase the release branch onto `main` and
   merge with `--no-ff`.
5. **Push, tag, publish & wait:** push `main`, create and push the immutable
   version tag, publish the non-prerelease GitHub Release with audited notes,
   approve the `stable` environment, and wait for the `stable` workflow to
   finish and verify all uploaded assets (`bleep-update.bin`, `bleep-recovery.bin`,
   `bleep-update.json`, `bleep-update.sig`, `bleep-update.bundle`, and
   `bleep-usb-migration.zip`).

## Signed Firmware Environments

Public ECDSA P-256 verification keys live in `keys/` (`development-2026-01` and
`stable-2026-01`). Matching private keys live exclusively in GitHub Environment
secrets (`OTA_SIGNING_PRIVATE_KEY`):

- **`development`:** signs the rolling `latest` prerelease after every passing
  push to `main` (`<custom_firmware_version>-dev`). The `latest` tag stays an
  asset-container reference whose assets and metadata are replaced in place.
- **`stable` (approval-protected):** signs non-prerelease GitHub Releases.

Both workflows build `bleep_recovery` and `bleep` independently, enforce the
`0xF0000` / `0x2C0000` raw size ceilings and schema-2 partition geometry
(`scripts/check_ota_layout.py`), generate canonical manifests + detached
signatures + single-request `bleep-update.bundle`, verify via
`scripts/verify_firmware_update.py`, and package `bleep-usb-migration.zip`. To
rotate a key, ship the new public key in a trusted release before switching the
environment secret.

## License

Ble(e)p uses [Apache-2.0](../LICENSE).
