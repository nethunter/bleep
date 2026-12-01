# Shared Bluetooth Mesh Core

Status: `Confirmed` (PB-GATT provisioning, crypto primitives, `AMSH` store v3, cross-brand proxy bearer) / `Research` (multi-member relay edge cases & interrupted-provisioning recovery).  
Source: `src/core/mesh/{mesh_initializer,mesh_repository,mesh_store,pb_gatt_provisioner,provisioning_policy,proxy_transport}.*`, `src/devices/aputure_light/crypto.*`.

## Transport & GATT UUIDs

- **Provisioning (PB-GATT):** service `0x1827`, Data In `0x2ADB`, Data Out `0x2ADC`. Uses P-256 ECDH with `Authentication Method = 0` (No-OOB). `provisioning_policy.h` (`supportsNoOobProvisioning`) accepts fixtures whose Capabilities PDU also advertises Static-OOB availability (such as Zhiyun X100).
- **Mesh Proxy:** service `0x1828`, Data In `0x2ADD`, Data Out `0x2ADE`.
- **Proxy advertisement matching:** post-provision discovery matches either the saved address/type or Mesh Proxy Network ID service data (`0x1828`, type `0x00`), verifying the 8-byte `k3(NetKey)` Network ID (`src/devices/aputure_light/ble_match.h`).

## Cryptographic Primitives & Framing

Implemented in `src/devices/aputure_light/crypto.*`:
- Key derivation: AES-CMAC `s1`, `k1`, `k2` (NID, encryption key, privacy key), `k3` (64-bit Network ID), and `k4` (6-bit AID).
- Network/transport security: AES-CCM (4-byte MIC for access/device messages, 8-byte MIC for segmented/application messages where required) plus AES-ECB privacy obfuscation (`PECB`).
- Segmented lower transport: 12-byte segments (`0x80` header, `seq_zero`, `seg_o`, `seg_n`), required for 20-byte `Config AppKey Add` and `Composition Data Status` reassembly.

## Persistence (`AMSH` Schema v3) & Sequence Allocation

Defined in `src/core/mesh/mesh_store.{h,cpp}` under NVS key `mesh`:
- **Magic & version:** `'A','M','S','H'`, `kSchemaVersion = 3`, `kMaxBlobSize = 2048`, protected by trailing 32-bit FNV-1a checksum. Non-v3 blobs are rejected as `ConfigLoadStatus::Corrupt` (no v1/v2 migration).
- **Network record:** `initialized`, 16-byte `networkKey`, 16-byte `applicationKey`, `ivIndex`, `provisionerAddress` (`0x0001`), `groupAddress` (`0xC000`), `nextUnicastAddress` (starts at `0x0002`), `sequenceHighWater`.
- **Node record:** `instanceId`, `model` (`DriverId`), `unicastAddress`, `elementCount`, `configured`, 16-byte `deviceKey`, 16-byte `deviceUuid`, `bleAddress`, `bleAddressType`, `controlGroupAddress`, `vendorCompanyId`, `vendorModelId`, `routingSelector`, `configurationVersion` (`3`).
- **`SequenceAllocator`:** reserves blocks of `kSequenceBlockSize = 256` up to `kSequenceMaximum = 0x1000000` and persists `sequenceHighWater` **before** radio writes so failed connections cannot cause nonce reuse.

## Transactional Creation & Cross-Brand Proxy Bearer

- **Transactional onboarding:** `mesh_initializer.*` creates network credentials in memory only when needed and persists only after provisioning and readiness succeed; failed or cancelled onboarding rolls back provisional node/unicast allocation while preserving any consumed sequence high-water. Once a fixture completes `Provisioning Complete` and the node is durably saved, later config failures preserve the node so it isn't orphaned.
- **One shared transport slot:** Aputure/amaran and Zhiyun members provisioned into the panel-owned mesh share `BleSlotKey {DriverId::PanelOwnedMesh, 1}` and one retained BLE proxy connection.
- **Gateway preference (`proxy_transport.cpp`):** if any active mesh user is `DriverId::ZhiyunLight`, `ProxyTransport::preferred()` selects a Zhiyun node as the proxy bearer because `0xFEE9` proprietary control is local to a Zhiyun GATT peer, while that same Zhiyun peer also proxies standard `0x1828` Mesh Network PDUs for Aputure/amaran members.
