#include "core/mesh/proxy_transport.h"

#include <cstring>

namespace studio::mesh {
namespace {

bool deadlineReached(uint32_t nowMs, uint32_t deadlineMs) {
  return static_cast<int32_t>(nowMs - deadlineMs) >= 0;
}

}  // namespace

ProxyTransport::UserSlot* ProxyTransport::slotFor(InstanceId instanceId) {
  if (instanceId == kInvalidInstanceId) return nullptr;
  for (UserSlot& slot : users_) {
    if (slot.instanceId == instanceId) return &slot;
  }
  return nullptr;
}

const ProxyTransport::UserSlot* ProxyTransport::slotFor(
    InstanceId instanceId) const {
  if (instanceId == kInvalidInstanceId) return nullptr;
  for (const UserSlot& slot : users_) {
    if (slot.instanceId == instanceId) return &slot;
  }
  return nullptr;
}

bool ProxyTransport::acquire(InstanceId instanceId) {
  if (instanceId == kInvalidInstanceId) return false;
  if (contains(instanceId)) return true;
  for (UserSlot& slot : users_) {
    if (slot.instanceId != kInvalidInstanceId) continue;
    slot = {};
    slot.instanceId = instanceId;
    return true;
  }
  return false;
}

void ProxyTransport::release(InstanceId instanceId) {
  for (UserSlot& slot : users_) {
    if (slot.instanceId == instanceId) slot = {};
  }
  if (empty()) {
    connected_ = false;
    connectedHasZhiyunService_ = false;
    connectedAddress_[0] = '\0';
    searchActive_ = false;
    searchStartedMs_ = 0;
  }
}

bool ProxyTransport::contains(InstanceId instanceId) const {
  return slotFor(instanceId) != nullptr;
}

bool ProxyTransport::empty() const {
  for (const UserSlot& slot : users_) {
    if (slot.instanceId != kInvalidInstanceId) return false;
  }
  return true;
}

void ProxyTransport::noteConnected(const char* address, bool hasZhiyunService,
                                   uint32_t) {
  connected_ = true;
  connectedHasZhiyunService_ = hasZhiyunService;
  searchActive_ = false;
  std::memset(connectedAddress_, 0, sizeof(connectedAddress_));
  if (address != nullptr) {
    std::strncpy(connectedAddress_, address, sizeof(connectedAddress_) - 1);
  }
}

void ProxyTransport::noteDisconnected(uint32_t nowMs) {
  connected_ = false;
  connectedHasZhiyunService_ = false;
  connectedAddress_[0] = '\0';
  if (!empty()) {
    searchActive_ = true;
    searchStartedMs_ = nowMs;
  }
}

void ProxyTransport::noteConnectAttemptStarted(uint32_t nowMs) {
  if (!searchActive_) {
    searchActive_ = true;
    searchStartedMs_ = nowMs;
  }
}

void ProxyTransport::noteNodeUnavailable(InstanceId instanceId, uint32_t nowMs,
                                         uint32_t cooldownMs) {
  UserSlot* slot = slotFor(instanceId);
  if (slot == nullptr) return;
  slot->cooldownActive = cooldownMs > 0;
  slot->cooldownUntilMs = nowMs + cooldownMs;
}

void ProxyTransport::clearNodeCooldown(InstanceId instanceId) {
  UserSlot* slot = slotFor(instanceId);
  if (slot == nullptr) return;
  slot->cooldownActive = false;
  slot->cooldownUntilMs = 0;
}

bool ProxyTransport::isNodeInCooldown(InstanceId instanceId,
                                      uint32_t nowMs) const {
  const UserSlot* slot = slotFor(instanceId);
  if (slot == nullptr || !slot->cooldownActive) return false;
  return !deadlineReached(nowMs, slot->cooldownUntilMs);
}

bool ProxyTransport::hasZhiyunUser(const StoreData& store) const {
  for (const UserSlot& slot : users_) {
    if (slot.instanceId == kInvalidInstanceId) continue;
    const NodeRecord* node = findNode(store, slot.instanceId);
    if (node != nullptr && node->model == DriverId::ZhiyunLight) return true;
  }
  return false;
}

bool ProxyTransport::hasAvailableZhiyunUser(const StoreData& store,
                                            uint32_t nowMs) const {
  for (const UserSlot& slot : users_) {
    if (slot.instanceId == kInvalidInstanceId) continue;
    const NodeRecord* node = findNode(store, slot.instanceId);
    if (node != nullptr && node->model == DriverId::ZhiyunLight &&
        !isNodeInCooldown(slot.instanceId, nowMs)) {
      return true;
    }
  }
  return false;
}

bool ProxyTransport::hasAputureUser(const StoreData& store) const {
  for (const UserSlot& slot : users_) {
    if (slot.instanceId == kInvalidInstanceId) continue;
    const NodeRecord* node = findNode(store, slot.instanceId);
    if (node != nullptr && node->model != DriverId::ZhiyunLight) return true;
  }
  return false;
}

bool ProxyTransport::zhiyunFallbackActive(const StoreData& store,
                                          uint32_t nowMs) const {
  if (!hasZhiyunUser(store) || !hasAputureUser(store)) return false;
  if (!hasAvailableZhiyunUser(store, nowMs)) return true;
  return !connected_ && searchActive_ &&
         deadlineReached(nowMs, searchStartedMs_ + kDefaultZhiyunWaitMs);
}

bool ProxyTransport::connectedSatisfies(const StoreData& store,
                                        uint32_t nowMs) const {
  if (!connected_) return false;
  return !requiresZhiyunService(store, nowMs) || connectedHasZhiyunService_;
}

InstanceId ProxyTransport::preferred(const StoreData& store) const {
  for (const UserSlot& slot : users_) {
    if (slot.instanceId == kInvalidInstanceId) continue;
    const NodeRecord* node = findNode(store, slot.instanceId);
    if (node != nullptr && node->model == DriverId::ZhiyunLight) {
      return slot.instanceId;
    }
  }
  for (const UserSlot& slot : users_) {
    if (slot.instanceId != kInvalidInstanceId) return slot.instanceId;
  }
  return kInvalidInstanceId;
}

InstanceId ProxyTransport::preferred(const StoreData& store,
                                     uint32_t nowMs) const {
  const bool fallback = zhiyunFallbackActive(store, nowMs);
  if (!fallback) {
    for (const UserSlot& slot : users_) {
      if (slot.instanceId == kInvalidInstanceId) continue;
      const NodeRecord* node = findNode(store, slot.instanceId);
      if (node != nullptr && node->model == DriverId::ZhiyunLight &&
          !isNodeInCooldown(slot.instanceId, nowMs)) {
        return slot.instanceId;
      }
    }
  }
  // Prefer a non-cooled-down Aputure / non-Zhiyun proxy when falling back or
  // when no Zhiyun user is active.
  for (const UserSlot& slot : users_) {
    if (slot.instanceId == kInvalidInstanceId) continue;
    const NodeRecord* node = findNode(store, slot.instanceId);
    if (node != nullptr && node->model != DriverId::ZhiyunLight &&
        !isNodeInCooldown(slot.instanceId, nowMs)) {
      return slot.instanceId;
    }
  }
  // Any non-cooled-down user.
  for (const UserSlot& slot : users_) {
    if (slot.instanceId != kInvalidInstanceId &&
        !isNodeInCooldown(slot.instanceId, nowMs)) {
      return slot.instanceId;
    }
  }
  // Last resort: return any active user so the caller never loses track of
  // remaining active lights.
  return preferred(store);
}

bool ProxyTransport::requiresZhiyunService(const StoreData& store) const {
  const NodeRecord* node = findNode(store, preferred(store));
  return node != nullptr && node->model == DriverId::ZhiyunLight;
}

bool ProxyTransport::requiresZhiyunService(const StoreData& store,
                                           uint32_t nowMs) const {
  if (zhiyunFallbackActive(store, nowMs)) return false;
  const NodeRecord* node = findNode(store, preferred(store, nowMs));
  return node != nullptr && node->model == DriverId::ZhiyunLight;
}

}  // namespace studio::mesh
