#pragma once

#include "core/ble/ble_backend.h"

namespace studio::ble {

class FakeBleBackend : public IBleCentralBackend {
 public:
  bool begin() override;
  void shutdown() override;
  void pump() override {}
  bool startScan() override;
  void stopScan() override;
  bool scanRunning() const override { return scanning_; }
  bool setScanDuty(uint16_t intervalUnits, uint16_t windowUnits) override;
  bool createLink(LinkHandle link, uint16_t connectTimeoutMs) override;
  void destroyLink(LinkHandle link) override;
  bool setPreferredConnectionParameters(
      LinkHandle link, const ConnectionParameters& parameters) override;
  void invalidateAttributeCache(LinkHandle link) override;
  bool connect(LinkHandle link, const Address& address,
               SecurityPolicy security) override;
  void disconnect(LinkHandle link) override;
  bool secure(LinkHandle link, SecurityPolicy security) override;
  bool updateConnectionParameters(
      LinkHandle link, const ConnectionParameters& parameters) override;
  bool deleteBond(const Address& address) override;
  void* nativeClient(LinkHandle link) override;
  bool popEvent(Event& event) override;
  uint32_t droppedEvents() const override { return droppedEvents_; }

  bool emit(const Event& event);
  bool emitAdvertisement(const Advertisement& advertisement);
  void setParameterUpdateResult(bool value) { parameterUpdateResult_ = value; }

  bool initialized() const { return initialized_; }
  uint32_t beginCalls() const { return beginCalls_; }
  uint32_t shutdownCalls() const { return shutdownCalls_; }
  uint32_t scanStarts() const { return scanStarts_; }
  uint32_t scanStops() const { return scanStops_; }
  uint32_t connectCalls(LinkHandle link) const;
  uint32_t disconnectCalls(LinkHandle link) const;
  uint32_t secureCalls(LinkHandle link) const;
  uint32_t parameterUpdateCalls(LinkHandle link) const;
  uint32_t preferredParameterCalls(LinkHandle link) const;
  uint32_t cacheInvalidateCalls(LinkHandle link) const;
  const ConnectionParameters& lastParameters(LinkHandle link) const;
  const ConnectionParameters& lastPreferredParameters(LinkHandle link) const;
  uint16_t lastScanInterval() const { return lastScanInterval_; }
  uint16_t lastScanWindow() const { return lastScanWindow_; }
  uint32_t bondDeleteCalls() const { return bondDeleteCalls_; }

 private:
  struct FakeSlot {
    bool created = false;
    uint16_t timeoutMs = 0;
    uint32_t connectCalls = 0;
    uint32_t disconnectCalls = 0;
    uint32_t secureCalls = 0;
    uint32_t parameterUpdateCalls = 0;
    uint32_t preferredParameterCalls = 0;
    uint32_t cacheInvalidateCalls = 0;
    Address lastAddress;
    SecurityPolicy security = SecurityPolicy::None;
    ConnectionParameters lastParameters;
    ConnectionParameters lastPreferredParameters;
  };

  struct QueuedEvent {
    Event event;
    uint32_t generation = 0;
  };

  QueuedEvent events_[CONFIG_BLE_EVENT_QUEUE_SIZE] = {};
  FakeSlot slots_[CONFIG_MAX_ACTIVE_LINKS] = {};
  uint32_t generations_[CONFIG_MAX_ACTIVE_LINKS] = {};
  size_t eventRead_ = 0;
  size_t eventWrite_ = 0;
  size_t eventCount_ = 0;
  uint32_t droppedEvents_ = 0;
  uint32_t beginCalls_ = 0;
  uint32_t shutdownCalls_ = 0;
  uint32_t scanStarts_ = 0;
  uint32_t scanStops_ = 0;
  uint16_t lastScanInterval_ = CONFIG_BLE_SCAN_INTERVAL_UNITS;
  uint16_t lastScanWindow_ = CONFIG_BLE_SCAN_WINDOW_UNITS;
  uint32_t bondDeleteCalls_ = 0;
  bool parameterUpdateResult_ = true;
  bool initialized_ = false;
  bool scanning_ = false;
};

}  // namespace studio::ble
