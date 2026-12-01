#pragma once

#include "core/device_types.h"
#include "core/mesh/mesh_store.h"

namespace studio::mesh {

// Reference-counted ownership and qualification policy for the one physical
// Mesh Proxy bearer shared by logical Aputure and Zhiyun light instances. The
// device runtime remains the BLE delegate; this object decides who owns the
// bearer and which saved node is qualified to proxy for the active users.
class ProxyTransport {
 public:
  static constexpr uint32_t kDefaultZhiyunWaitMs = 7000;
  static constexpr uint32_t kDefaultNodeCooldownMs = 15000;

  bool acquire(InstanceId instanceId);
  void release(InstanceId instanceId);
  bool contains(InstanceId instanceId) const;
  bool empty() const;

  void noteConnected(const char* address, bool hasZhiyunService,
                     uint32_t nowMs = 0);
  void noteDisconnected(uint32_t nowMs = 0);
  void noteConnectAttemptStarted(uint32_t nowMs);
  void noteNodeUnavailable(InstanceId instanceId, uint32_t nowMs,
                           uint32_t cooldownMs = kDefaultNodeCooldownMs);
  void clearNodeCooldown(InstanceId instanceId);
  bool isNodeInCooldown(InstanceId instanceId, uint32_t nowMs) const;

  const char* connectedAddress() const { return connectedAddress_; }
  bool connected() const { return connected_; }
  bool connectedHasZhiyunService() const { return connectedHasZhiyunService_; }
  bool connectedSatisfies(const StoreData& store, uint32_t nowMs = 0) const;

  bool zhiyunFallbackActive(const StoreData& store, uint32_t nowMs) const;
  InstanceId preferred(const StoreData& store) const;
  InstanceId preferred(const StoreData& store, uint32_t nowMs) const;
  bool requiresZhiyunService(const StoreData& store) const;
  bool requiresZhiyunService(const StoreData& store, uint32_t nowMs) const;

 private:
  struct UserSlot {
    InstanceId instanceId = kInvalidInstanceId;
    uint32_t cooldownUntilMs = 0;
    bool cooldownActive = false;
  };
  UserSlot* slotFor(InstanceId instanceId);
  const UserSlot* slotFor(InstanceId instanceId) const;
  bool hasZhiyunUser(const StoreData& store) const;
  bool hasAvailableZhiyunUser(const StoreData& store, uint32_t nowMs) const;
  bool hasAputureUser(const StoreData& store) const;

  UserSlot users_[CONFIG_MAX_ACTIVE_INSTANCES] = {};
  char connectedAddress_[kBleAddressCapacity] = "";
  bool connected_ = false;
  bool connectedHasZhiyunService_ = false;
  bool searchActive_ = false;
  uint32_t searchStartedMs_ = 0;
};

}  // namespace studio::mesh
