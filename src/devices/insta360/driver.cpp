#include "devices/insta360/driver.h"

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <cstring>
#include <new>
#include <vector>

#include "core/ble/ble_runtime.h"
#include "core/ble/peripheral_dispatcher.h"
#include "devices/camera_peripheral/gatt.h"
#include "devices/insta360/protocol.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/queue.h"

namespace studio {
namespace {

constexpr uint16_t kNoConnection = 0xffff;
constexpr uint32_t kCommandTimeoutMs = 10000;
constexpr uint32_t kWakeTimeoutMs = 60000;
constexpr uint32_t kInitialSyncTimeoutMs = 15000;
constexpr uint32_t kSyncFallbackWindowMs = 1500;
constexpr uint32_t kRemoteIdentitySliceMs = 4000;
constexpr size_t kMaxCameraWriteLength = 64;
constexpr size_t kMaxOwnedHandles = 8;
constexpr uint8_t kInitialDiagnosticWriteLimit = 16;

bool deadlineReached(uint32_t now, uint32_t deadline) {
  return deadline != 0 && static_cast<int32_t>(now - deadline) >= 0;
}

Print& diagnosticOutput() {
#if ARDUINO_USB_CDC_ON_BOOT
  return Serial0;
#else
  return Serial;
#endif
}

const char* captureModeName(insta360::CaptureMode mode) {
  return mode == insta360::CaptureMode::Video ? "video" : "photo";
}

const char* capturePhaseName(insta360::CapturePhase phase) {
  switch (phase) {
    case insta360::CapturePhase::Idle: return "idle";
    case insta360::CapturePhase::Starting: return "starting";
    case insta360::CapturePhase::Active: return "active";
    case insta360::CapturePhase::Stopping: return "stopping";
    case insta360::CapturePhase::Saving: return "saving";
    default: return "unknown";
  }
}

const char* remoteProtocolName(insta360::RemoteProtocol protocol) {
  return protocol == insta360::RemoteProtocol::Mini ? "mini" : "gps";
}

}  // namespace

class Insta360Driver::Runtime : public ble::BleCentralDelegate,
                                public ble::PeripheralListener,
                                private NimBLECharacteristicCallbacks {
 public:
  enum class EventType : uint8_t {
    Connected,
    Disconnected,
    CameraWrite,
    Subscription,
  };
  struct Event {
    EventType type = EventType::Disconnected;
    uint16_t handle = kNoConnection;
    uint8_t addressType = 0;
    uint8_t length = 0;
    uint16_t actualLength = 0;
    uint16_t subscriptionValue = 0;
    insta360::RemoteProtocol protocol = insta360::RemoteProtocol::Gps;
    uint8_t data[kMaxCameraWriteLength] = {};
    char address[kBleAddressCapacity] = "";
    char name[kBleNameCapacity] = "";
  };

  bool begin() {
    if (initialized_) {
      shutdown_ = false;
      return true;
    }
    queue_ = xQueueCreate(24, sizeof(Event));
    if (queue_ == nullptr) return false;
    radioRetained_ = ble::bleCentral().retainRadio();
    if (!radioRetained_) return fail();
    server_ = NimBLEDevice::createServer();
    if (server_ == nullptr || !ble::registerPeripheralListener(server_, this)) {
      return fail();
    }
    camera_peripheral::GattServices services;
    if (!camera_peripheral::ensureGattServices(server_, services)) return fail();
    write_ = services.instaWrite;
    notify_ = services.instaNotify;
    if (write_ == nullptr || notify_ == nullptr) return fail();
    write_->setCallbacks(this);
    notify_->setCallbacks(this);
    initialized_ = true;
    shutdown_ = false;
    return true;
  }

  bool isInitialized() const { return initialized_; }

  void cancelShutdown() {
    if (initialized_) {
      shutdown_ = false;
    }
  }

  void setCameraScan(bool active) {
    if (!initialized_) return;
    if (shutdown_) active = false;
    if (cameraScanActive_ == active) return;
    if (ble::bleCentral().setRadioScanObserver(this, active)) {
      cameraScanActive_ = active;
    }
  }

  bool advertiseNormal(bool gpsNeeded, bool miniNeeded) {
    if (!initialized_ || shutdown_) return false;
    if (!gpsNeeded && !miniNeeded) return false;
    const uint32_t now = millis();
    insta360::RemoteProtocol desired = insta360::RemoteProtocol::Gps;
    if (gpsNeeded && miniNeeded) {
      if (advertisingMode_ == AdvertisingMode::Normal &&
          !deadlineReached(now, identitySliceDeadlineMs_)) {
        desired = advertisedProtocol_;
      } else if (advertisingMode_ == AdvertisingMode::Normal) {
        desired = advertisedProtocol_ == insta360::RemoteProtocol::Gps
                      ? insta360::RemoteProtocol::Mini
                      : insta360::RemoteProtocol::Gps;
      }
    } else if (miniNeeded) {
      desired = insta360::RemoteProtocol::Mini;
    }
    if (advertisingMode_ != AdvertisingMode::Normal ||
        advertisedProtocol_ != desired) {
      ble::releasePeripheralAdvertising(this, millis());
      portENTER_CRITICAL(&stateMux_);
      advertisingMode_ = AdvertisingMode::Normal;
      advertisedProtocol_ = desired;
      portEXIT_CRITICAL(&stateMux_);
      identitySliceDeadlineMs_ = now + kRemoteIdentitySliceMs;
    }
    return advertiseRemoteIdentity(desired);
  }

  bool startWake(const char* cameraName, insta360::RemoteProtocol protocol) {
    if (!initialized_ || shutdown_) return false;
    if (!insta360::buildWakeAdvertisementData(
            cameraName, wakeAdvertisementData_, wakeScanResponseData_)) {
      return false;
    }
    wakeDeadlineMs_ = millis() + kWakeTimeoutMs;
    wakeTimedOut_ = false;
    if (advertisingMode_ != AdvertisingMode::Wake) {
      ble::releasePeripheralAdvertising(this, millis());
      portENTER_CRITICAL(&stateMux_);
      advertisingMode_ = AdvertisingMode::Wake;
      advertisedProtocol_ = protocol;
      portEXIT_CRITICAL(&stateMux_);
      identitySliceDeadlineMs_ = 0;
    } else {
      portENTER_CRITICAL(&stateMux_);
      advertisedProtocol_ = protocol;
      portEXIT_CRITICAL(&stateMux_);
    }
    return maintainWake();
  }

  bool maintainWake() {
    if (advertisingMode_ != AdvertisingMode::Wake) return false;
    if (deadlineReached(millis(), wakeDeadlineMs_)) {
      wakeTimedOut_ = true;
      stopAdvertising();
      return false;
    }
    return advertiseWakeIdentity();
  }

  bool consumeWakeTimeout() {
    const bool timedOut = wakeTimedOut_;
    wakeTimedOut_ = false;
    return timedOut;
  }

  void cancelWake() {
    if (advertisingMode_ == AdvertisingMode::Wake) stopAdvertising();
    wakeTimedOut_ = false;
  }

  void stopAdvertising() {
    ble::releasePeripheralAdvertising(this, millis());
    portENTER_CRITICAL(&stateMux_);
    advertisingMode_ = AdvertisingMode::None;
    portEXIT_CRITICAL(&stateMux_);
    wakeDeadlineMs_ = 0;
    identitySliceDeadlineMs_ = 0;
  }

  bool notifyCommand(uint16_t handle, const uint8_t* data, size_t len) {
    return notify_ != nullptr && handle != kNoConnection &&
           notify_->notify(data, len, handle);
  }

  bool disconnectCamera(uint16_t handle) {
    return server_ != nullptr && handle != kNoConnection &&
           server_->disconnect(handle);
  }

  void disconnectOwnedHandle(uint16_t handle) {
    if (handle == kNoConnection) return;
    removeOwnedHandle(handle);
    if (server_ != nullptr && isPeerConnected(handle)) {
      recordDisconnectingHandle(handle);
      server_->disconnect(handle);
    }
  }

  bool pop(Event& event) {
    return queue_ != nullptr && xQueueReceive(queue_, &event, 0) == pdTRUE;
  }

  void shutdown() {
    if (shutdown_) return;
    shutdown_ = true;
    setCameraScan(false);
    stopAdvertising();
    uint16_t handles[kMaxOwnedHandles];
    portENTER_CRITICAL(&stateMux_);
    for (size_t i = 0; i < kMaxOwnedHandles; ++i) {
      handles[i] = ownedHandles_[i];
      ownedHandles_[i] = kNoConnection;
    }
    portEXIT_CRITICAL(&stateMux_);
    if (server_ != nullptr) {
      for (uint16_t handle : handles) {
        if (handle != kNoConnection && isPeerConnected(handle)) {
          recordDisconnectingHandle(handle);
          server_->disconnect(handle);
        }
      }
    }
  }

  bool finishShutdown() {
    if (!shutdown_ || hasPendingOwnedDisconnects()) {
      return false;
    }
    if (cameraScanActive_) {
      ble::bleCentral().setRadioScanObserver(this, false);
      cameraScanActive_ = false;
    }
    if (write_ != nullptr) write_->setCallbacks(nullptr);
    if (notify_ != nullptr) notify_->setCallbacks(nullptr);
    ble::unregisterPeripheralListener(this);
    server_ = nullptr;
    write_ = nullptr;
    notify_ = nullptr;
    if (radioRetained_) {
      ble::bleCentral().releaseRadio();
      radioRetained_ = false;
    }
    if (queue_ != nullptr) vQueueDelete(queue_);
    queue_ = nullptr;
    initialized_ = false;
    shutdown_ = false;
    return true;
  }

  void onBleAdvertisement(ble::LinkHandle,
                          const ble::Advertisement& advertisement) override {
    char name[kBleNameCapacity] = "";
    if (!ble::advertisementName(advertisement, name, sizeof(name)) ||
        !insta360::matchesCameraName(name)) {
      return;
    }
    rememberCandidate(advertisement.address.value,
                      advertisement.address.type, name);
  }

  void rememberCandidate(const char* address, uint8_t type,
                         const char* name) {
    if (address == nullptr || address[0] == '\0') return;
    portENTER_CRITICAL(&stateMux_);
    Candidate* candidate = nullptr;
    Candidate* oldest = nullptr;
    for (Candidate& item : candidates_) {
      if (std::strcmp(item.address, address) == 0) {
        candidate = &item;
        break;
      }
      if (item.address[0] == '\0') {
        if (candidate == nullptr) candidate = &item;
      } else if (oldest == nullptr || item.lastSeenSeq < oldest->lastSeenSeq) {
        oldest = &item;
      }
    }
    if (candidate == nullptr) candidate = oldest;
    if (candidate != nullptr) {
      std::memset(candidate->address, 0, sizeof(candidate->address));
      std::strncpy(candidate->address, address,
                   sizeof(candidate->address) - 1);
      candidate->type = type;
      candidate->lastSeenSeq = ++candidateSeq_;
      if (name != nullptr) {
        std::memset(candidate->name, 0, sizeof(candidate->name));
        std::strncpy(candidate->name, name, sizeof(candidate->name) - 1);
        candidate->name[sizeof(candidate->name) - 1] = '\0';
      }
    }
    portEXIT_CRITICAL(&stateMux_);
  }

  bool lookupCandidateNameBySerial(const char* serial, char* output,
                                   size_t capacity) const {
    if (serial == nullptr || std::strlen(serial) != 6 || output == nullptr ||
        capacity == 0) {
      return false;
    }
    bool found = false;
    portENTER_CRITICAL(&stateMux_);
    for (const Candidate& item : candidates_) {
      if (item.name[0] == '\0' || !insta360::matchesCameraName(item.name)) {
        continue;
      }
      const char* tail = std::strrchr(item.name, ' ');
      if (tail != nullptr && std::strcmp(tail + 1, serial) == 0) {
        std::strncpy(output, item.name, capacity - 1);
        output[capacity - 1] = '\0';
        found = true;
        break;
      }
    }
    portEXIT_CRITICAL(&stateMux_);
    return found;
  }

  void onBleEvent(ble::LinkHandle, const ble::Event&) override {}

  bool acceptsPeripheralPeer(const char* address) const override {
    // ORBIT is serial-addressed and only active for one explicit wake request.
    // Claim its returning central even if the X5 presents a new unresolved
    // address; otherwise the generic Phone Camera fallback can own the link.
    if (address == nullptr) return false;
    bool accepted = false;
    portENTER_CRITICAL(&stateMux_);
    if (advertisingMode_ == AdvertisingMode::Wake) {
      accepted = true;
    } else {
      for (const Candidate& candidate : candidates_) {
        if (candidate.address[0] != '\0' &&
            std::strcmp(candidate.address, address) == 0) {
          accepted = true;
          break;
        }
      }
    }
    portEXIT_CRITICAL(&stateMux_);
    return accepted;
  }

  void onPeripheralConnected(NimBLEConnInfo& info) override {
    addOwnedHandle(info.getConnHandle());
    pushConnection(EventType::Connected, info);
  }

  void onPeripheralDisconnected(NimBLEConnInfo& info) override {
    removeOwnedHandle(info.getConnHandle());
    pushConnection(EventType::Disconnected, info);
  }

  void onPeripheralAuthentication(NimBLEConnInfo&) override {}

 private:
  enum class AdvertisingMode : uint8_t { None, Normal, Wake };
  struct Candidate {
    char address[kBleAddressCapacity] = "";
    uint8_t type = 0;
    uint32_t lastSeenSeq = 0;
    char name[kBleNameCapacity] = "";
  };

  void addOwnedHandle(uint16_t handle) {
    if (handle == kNoConnection) return;
    portENTER_CRITICAL(&stateMux_);
    for (uint16_t existing : ownedHandles_) {
      if (existing == handle) {
        portEXIT_CRITICAL(&stateMux_);
        return;
      }
    }
    for (uint16_t& slot : ownedHandles_) {
      if (slot == kNoConnection) {
        slot = handle;
        break;
      }
    }
    portEXIT_CRITICAL(&stateMux_);
  }

  void removeOwnedHandle(uint16_t handle) {
    if (handle == kNoConnection) return;
    portENTER_CRITICAL(&stateMux_);
    for (uint16_t& slot : ownedHandles_) {
      if (slot == handle) slot = kNoConnection;
    }
    portEXIT_CRITICAL(&stateMux_);
  }

  void recordDisconnectingHandle(uint16_t handle) {
    for (uint16_t existing : disconnectingHandles_) {
      if (existing == handle) return;
    }
    for (uint16_t& slot : disconnectingHandles_) {
      if (slot == kNoConnection) {
        slot = handle;
        return;
      }
    }
  }

  bool isPeerConnected(uint16_t handle) const {
    if (server_ == nullptr || handle == kNoConnection) return false;
    const std::vector<uint16_t> peers = server_->getPeerDevices();
    for (uint16_t peer : peers) {
      if (peer == handle) return true;
    }
    return false;
  }

  bool hasPendingOwnedDisconnects() {
    if (server_ == nullptr) {
      for (uint16_t& slot : disconnectingHandles_) slot = kNoConnection;
      return false;
    }
    const std::vector<uint16_t> peers = server_->getPeerDevices();
    bool pending = false;
    for (uint16_t& slot : disconnectingHandles_) {
      if (slot == kNoConnection) continue;
      bool stillConnected = false;
      for (uint16_t peer : peers) {
        if (peer == slot) {
          stillConnected = true;
          break;
        }
      }
      if (!stillConnected) {
        slot = kNoConnection;
      } else {
        pending = true;
      }
    }
    return pending;
  }

  bool advertiseRemoteIdentity(insta360::RemoteProtocol protocol) {
    ble::PeripheralAdvertisement advertisement;
    if (protocol == insta360::RemoteProtocol::Mini) {
      advertisement.diagnosticTag = "insta360_mini";
      advertisement.rawAdvertisementData = insta360::kMiniAdvertisementData;
      advertisement.rawAdvertisementDataLength =
          sizeof(insta360::kMiniAdvertisementData);
      advertisement.rawScanResponseData = insta360::kMiniScanResponseData;
      advertisement.rawScanResponseDataLength =
          sizeof(insta360::kMiniScanResponseData);
    } else {
      advertisement.diagnosticTag = "insta360_gps";
      advertisement.rawAdvertisementData = insta360::kGpsAdvertisementData;
      advertisement.rawAdvertisementDataLength =
          sizeof(insta360::kGpsAdvertisementData);
      advertisement.rawScanResponseData = insta360::kGpsScanResponseData;
      advertisement.rawScanResponseDataLength =
          sizeof(insta360::kGpsScanResponseData);
    }
    return ble::requestPeripheralAdvertising(this, advertisement, millis());
  }

  bool advertiseWakeIdentity() {
    ble::PeripheralAdvertisement advertisement;
    advertisement.diagnosticTag = "insta360_wake";
    advertisement.rawAdvertisementData = wakeAdvertisementData_;
    advertisement.rawAdvertisementDataLength = sizeof(wakeAdvertisementData_);
    advertisement.rawScanResponseData = wakeScanResponseData_;
    advertisement.rawScanResponseDataLength = sizeof(wakeScanResponseData_);
    return ble::requestPeripheralAdvertising(this, advertisement, millis());
  }

  bool fail() {
    shutdown_ = true;
    for (uint16_t& slot : disconnectingHandles_) slot = kNoConnection;
    finishShutdown();
    return false;
  }

  void pushConnection(EventType type, NimBLEConnInfo& info) {
    if (queue_ == nullptr) return;
    Event event;
    event.type = type;
    event.handle = info.getConnHandle();
    NimBLEAddress address = info.getIdAddress();
    if (type == EventType::Connected) {
      const NimBLEAddress currentAddress = info.getAddress();
      address = acceptsPeripheralPeer(currentAddress.toString().c_str())
                    ? currentAddress
                    : info.getIdAddress();
    }
    event.addressType = address.getType();
    std::strncpy(event.address, address.toString().c_str(),
                 sizeof(event.address) - 1);
    portENTER_CRITICAL(&stateMux_);
    event.protocol = advertisedProtocol_;
    for (const Candidate& candidate : candidates_) {
      if (std::strcmp(candidate.address, event.address) == 0) {
        std::strncpy(event.name, candidate.name, sizeof(event.name) - 1);
        break;
      }
    }
    portEXIT_CRITICAL(&stateMux_);
    xQueueSend(queue_, &event, 0);
  }

  void onWrite(NimBLECharacteristic* characteristic,
               NimBLEConnInfo& info) override {
    if (queue_ == nullptr || characteristic != write_) return;
    const NimBLEAttValue& value = characteristic->getValue();
    Event event;
    event.type = EventType::CameraWrite;
    event.handle = info.getConnHandle();
    event.actualLength = static_cast<uint16_t>(value.size());
    event.length = value.size() <= kMaxCameraWriteLength
                       ? static_cast<uint8_t>(value.size())
                       : 0;
    if (event.length != 0) {
      std::memcpy(event.data, value.data(), event.length);
    }
    xQueueSend(queue_, &event, 0);
  }

  void onSubscribe(NimBLECharacteristic* characteristic,
                   NimBLEConnInfo& info, uint16_t subValue) override {
    if (queue_ == nullptr || characteristic != notify_) return;
    Event event;
    event.type = EventType::Subscription;
    event.handle = info.getConnHandle();
    event.subscriptionValue = subValue;
    xQueueSend(queue_, &event, 0);
  }

  mutable portMUX_TYPE stateMux_ = portMUX_INITIALIZER_UNLOCKED;
  uint16_t ownedHandles_[kMaxOwnedHandles] = {
      kNoConnection, kNoConnection, kNoConnection, kNoConnection,
      kNoConnection, kNoConnection, kNoConnection, kNoConnection};
  uint16_t disconnectingHandles_[kMaxOwnedHandles] = {
      kNoConnection, kNoConnection, kNoConnection, kNoConnection,
      kNoConnection, kNoConnection, kNoConnection, kNoConnection};
  QueueHandle_t queue_ = nullptr;
  NimBLEServer* server_ = nullptr;
  NimBLECharacteristic* write_ = nullptr;
  NimBLECharacteristic* notify_ = nullptr;
  Candidate candidates_[8] = {};
  uint32_t candidateSeq_ = 0;
  uint8_t wakeAdvertisementData_[insta360::kWakeAdvertisementDataLength] = {};
  uint8_t wakeScanResponseData_[insta360::kWakeScanResponseDataLength] = {};
  uint32_t wakeDeadlineMs_ = 0;
  uint32_t identitySliceDeadlineMs_ = 0;
  AdvertisingMode advertisingMode_ = AdvertisingMode::None;
  insta360::RemoteProtocol advertisedProtocol_ =
      insta360::RemoteProtocol::Gps;
  bool radioRetained_ = false;
  bool cameraScanActive_ = false;
  bool initialized_ = false;
  bool shutdown_ = false;
  bool wakeTimedOut_ = false;
};

Insta360Driver::Session* Insta360Driver::sessionFor(InstanceId id) {
  for (Session* session : sessions_) {
    if (session != nullptr && session->instanceId == id) return session;
  }
  return nullptr;
}

const Insta360Driver::Session* Insta360Driver::sessionFor(InstanceId id) const {
  for (const Session* session : sessions_) {
    if (session != nullptr && session->instanceId == id) return session;
  }
  return nullptr;
}

Insta360Driver::Session* Insta360Driver::sessionForAddress(
    const char* address, insta360::RemoteProtocol protocol) {
  for (Session* session : sessions_) {
    if (session != nullptr && session->paired &&
        session->state.protocol == protocol &&
        std::strcmp(session->address, address) == 0) {
      return session;
    }
  }
  return nullptr;
}

Insta360Driver::Session* Insta360Driver::sessionForHandle(uint16_t handle) {
  for (Session* session : sessions_) {
    if (session != nullptr && session->connHandle == handle) return session;
  }
  return nullptr;
}

Insta360Driver::Session* Insta360Driver::firstAwaiting(
    insta360::RemoteProtocol protocol) {
  for (Session* session : sessions_) {
    if (session != nullptr && !session->paired &&
        session->state.protocol == protocol) {
      return session;
    }
  }
  return nullptr;
}

Insta360Driver::Session* Insta360Driver::firstPoweringOn() {
  for (Session* session : sessions_) {
    if (session != nullptr &&
        session->state.power == insta360::State::Power::PoweringOn) {
      return session;
    }
  }
  return nullptr;
}

bool Insta360Driver::activate(const DeviceRecord& record) {
  if (sessionFor(record.instanceId) != nullptr) return true;
  if (runtime_ == nullptr) {
    runtime_ = new (std::nothrow) Runtime;
    if (runtime_ == nullptr || !runtime_->begin()) {
      delete runtime_;
      runtime_ = nullptr;
      return false;
    }
  } else {
    runtime_->cancelShutdown();
    if (!runtime_->isInitialized() && !runtime_->begin()) {
      delete runtime_;
      runtime_ = nullptr;
      return false;
    }
  }
  for (Session*& session : sessions_) {
    if (session != nullptr) continue;
    session = new (std::nothrow) Session;
    if (session == nullptr) {
      bool any = false;
      for (Session* item : sessions_) any |= item != nullptr;
      if (!any) {
        runtime_->shutdown();
        if (runtime_->finishShutdown()) {
          delete runtime_;
          runtime_ = nullptr;
        }
      }
      return false;
    }
    session->instanceId = record.instanceId;
    session->paired = record.paired && record.bleAddress[0] != '\0';
    session->addressType = record.bleAddressType;
    std::strncpy(session->address, record.bleAddress,
                 sizeof(session->address) - 1);
    std::strncpy(session->state.deviceName,
                 record.bleName[0] != '\0' ? record.bleName
                                            : record.displayName,
                 sizeof(session->state.deviceName) - 1);
    session->state.protocol = record.driverId == DriverId::Insta360Mini
                                  ? insta360::RemoteProtocol::Mini
                                  : insta360::RemoteProtocol::Gps;
    session->state.goUltraExperimental =
        insta360::isGoUltra(session->state.deviceName);
    char canonical[kDeviceNameCapacity] = "";
    session->metadataRepairPending =
        insta360::isGenericDisplayName(record.displayName) &&
        insta360::canonicalDisplayName(record.bleName, canonical,
                                       sizeof(canonical));
    session->state.link = insta360::State::Link::Scanning;
    if (session->paired) {
      runtime_->rememberCandidate(session->address, session->addressType,
                                  session->state.deviceName);
    }
    updateAdvertising();
    updateCameraScan();
    return true;
  }
  return false;
}

bool Insta360Driver::resume(const DeviceRecord& record) {
  Session* session = sessionFor(record.instanceId);
  if (session == nullptr) return false;
  if (session->state.power == insta360::State::Power::Off &&
      session->connHandle == kNoConnection &&
      !session->state.powerCommandPending) {
    session->state.powerCommandPending = true;
    session->state.powerCommandFailed = false;
    session->powerOnRequested = true;
  }
  return true;
}

bool Insta360Driver::retainWhileDisconnected(InstanceId id) const {
  const Session* session = sessionFor(id);
  return session != nullptr && session->state.power == insta360::State::Power::Off;
}

void Insta360Driver::deactivate(InstanceId id) {
  Session* session = sessionFor(id);
  if (session == nullptr) return;
  for (Session*& item : sessions_) {
    if (item == session) {
      if (runtime_ != nullptr && item->connHandle != kNoConnection) {
        runtime_->disconnectOwnedHandle(item->connHandle);
      }
      delete item;
      item = nullptr;
      break;
    }
  }
  bool any = false;
  for (Session* item : sessions_) any |= item != nullptr;
  if (any) {
    updateAdvertising();
    updateCameraScan();
  } else if (runtime_ != nullptr) {
    runtime_->shutdown();
    if (runtime_->finishShutdown()) {
      delete runtime_;
      runtime_ = nullptr;
    }
  }
}

void Insta360Driver::loop() {
  if (runtime_ == nullptr) return;
  Runtime::Event event;
  while (runtime_->pop(event)) {
    if (event.type == Runtime::EventType::CameraWrite) {
      Session* session = sessionForHandle(event.handle);
      if (session == nullptr) continue;
      if (session->state.protocol == insta360::RemoteProtocol::Mini &&
          session->state.power == insta360::State::Power::PoweringOff &&
          insta360::isPowerOffAccepted(event.data, event.length)) {
        const bool disconnecting = runtime_->disconnectCamera(event.handle);
        session->commandDeadlineMs = millis() + kCommandTimeoutMs;
        diagnosticOutput().printf(
            "insta360_power event=shutdown_accepted handle=%u "
            "disconnecting=%u\n",
            event.handle, disconnecting ? 1 : 0);
        continue;
      }
      if (session->diagnosticWritesRemaining != 0) {
        --session->diagnosticWritesRemaining;
        ++session->diagnosticWritesSeen;
        const bool stateCandidate =
            event.length >= 5 && event.data[0] == 0xfe &&
            event.data[1] == 0xef && event.data[2] == 0xfe &&
            ((event.data[3] == 0x10 && event.data[4] == 0x80) ||
             event.data[3] == 0x55);
        Print& output = diagnosticOutput();
        output.printf("insta360_sync event=ce81_write handle=%u index=%u len=%u",
                      event.handle, session->diagnosticWritesSeen,
                      event.actualLength);
        if (stateCandidate) {
          output.print(" bytes=");
          for (uint8_t i = 0; i < event.length; ++i) {
            output.printf("%02X", event.data[i]);
            if (i + 1 != event.length) output.print(' ');
          }
        }
        output.println();
      }
      if (!insta360::matchesCameraName(session->state.deviceName)) {
        char serial[7] = "";
        char resolvedName[kBleNameCapacity] = "";
        if (insta360::decodeCameraSerial(event.data, event.length, serial) &&
            runtime_->lookupCandidateNameBySerial(serial, resolvedName,
                                                  sizeof(resolvedName))) {
          std::strncpy(session->state.deviceName, resolvedName,
                       sizeof(session->state.deviceName) - 1);
          session->state.deviceName[sizeof(session->state.deviceName) - 1] =
              '\0';
          session->state.goUltraExperimental =
              insta360::isGoUltra(session->state.deviceName);
          session->pairingChanged = true;
        }
      }
      insta360::CaptureStatus status;
      if (!insta360::decodeCaptureStatus(event.data, event.length, status)) {
        continue;
      }
      if (!session->syncConfirmed) {
        session->syncConfirmed = true;
        session->syncFallbackApplied = false;
        session->syncDeadlineMs = 0;
        diagnosticOutput().printf(
            "insta360_sync event=state handle=%u mode=%s phase=%s elapsed_ms=%lu\n",
            event.handle, captureModeName(status.mode),
            capturePhaseName(status.phase),
            static_cast<unsigned long>(millis() - session->connectedAtMs));
      }
      session->state.power = insta360::State::Power::On;
      session->state.powerCommandPending = false;
      session->state.powerCommandFailed = false;
      if (status.mode == insta360::CaptureMode::Video) {
        session->state.photo = insta360::State::Photo::Unknown;
        switch (status.phase) {
          case insta360::CapturePhase::Idle:
            session->state.recording = insta360::State::Recording::Stopped;
            session->state.recordingConfirmed = true;
            if (session->triggerTarget == Session::TriggerTarget::Stop) {
              session->state.triggerPending = false;
              session->triggerTarget = Session::TriggerTarget::None;
            }
            break;
          case insta360::CapturePhase::Starting:
            session->state.recording = insta360::State::Recording::Starting;
            session->state.recordingConfirmed = false;
            break;
          case insta360::CapturePhase::Active:
            session->state.recording = insta360::State::Recording::Recording;
            session->state.recordingConfirmed = true;
            if (session->triggerTarget == Session::TriggerTarget::Start) {
              session->state.triggerPending = false;
              session->triggerTarget = Session::TriggerTarget::None;
            }
            break;
          case insta360::CapturePhase::Stopping:
            session->state.recording = insta360::State::Recording::Stopping;
            session->state.recordingConfirmed = false;
            break;
          default:
            break;
        }
      } else {
        session->state.recording = insta360::State::Recording::Unknown;
        session->state.recordingConfirmed = false;
        switch (status.phase) {
          case insta360::CapturePhase::Idle:
            session->state.photo = insta360::State::Photo::Idle;
            break;
          case insta360::CapturePhase::Starting:
            session->state.photo = insta360::State::Photo::Starting;
            break;
          case insta360::CapturePhase::Active:
            session->state.photo = insta360::State::Photo::Capturing;
            break;
          case insta360::CapturePhase::Saving:
            session->state.photo = insta360::State::Photo::Saving;
            break;
          default:
            break;
        }
      }
      continue;
    }

    if (event.type == Runtime::EventType::Subscription) {
      Session* session = sessionForHandle(event.handle);
      if (session == nullptr) continue;
      const bool enabled = (event.subscriptionValue & 0x0001) != 0;
      if (enabled && !session->subscriptionEnabled) {
        session->subscribedAtMs = millis();
      }
      session->subscriptionEnabled = enabled;
      diagnosticOutput().printf(
          "insta360_sync event=ce82_subscription handle=%u value=%u elapsed_ms=%lu\n",
          event.handle, event.subscriptionValue,
          static_cast<unsigned long>(millis() - session->connectedAtMs));
      continue;
    }

    Session* session = nullptr;
    if (event.type == Runtime::EventType::Connected) {
      session = firstPoweringOn();
      if (session != nullptr) {
        diagnosticOutput().printf(
            "insta360_wake event=peer_routed handle=%u reason=wake_owner\n",
            event.handle);
      }
      if (session == nullptr) {
        session = sessionForAddress(event.address, event.protocol);
      }
      if (session == nullptr) session = firstAwaiting(event.protocol);
      if (session == nullptr) continue;
      runtime_->cancelWake();
      session->connHandle = event.handle;
      session->paired = true;
      session->pairingChanged = true;
      session->addressType = event.addressType;
      std::strncpy(session->address, event.address,
                   sizeof(session->address) - 1);
      if (event.name[0] != '\0') {
        std::strncpy(session->state.deviceName, event.name,
                     sizeof(session->state.deviceName) - 1);
      }
      session->state.goUltraExperimental =
          insta360::isGoUltra(session->state.deviceName);
      session->state.link = insta360::State::Link::Connected;
      session->state.power = insta360::State::Power::On;
      session->state.recording = insta360::State::Recording::Unknown;
      session->state.recordingConfirmed = false;
      session->state.photo = insta360::State::Photo::Unknown;
      session->state.powerCommandPending = false;
      session->state.powerCommandFailed = false;
      session->connectedAtMs = millis();
      session->subscribedAtMs = 0;
      session->syncDeadlineMs = session->connectedAtMs + kInitialSyncTimeoutMs;
      session->diagnosticWritesRemaining = kInitialDiagnosticWriteLimit;
      session->diagnosticWritesSeen = 0;
      session->syncConfirmed = false;
      session->syncFallbackApplied = false;
      session->subscriptionEnabled = false;
      diagnosticOutput().printf(
          "insta360_sync event=connected handle=%u protocol=%s timeout_ms=%lu\n",
          event.handle, remoteProtocolName(session->state.protocol),
          static_cast<unsigned long>(kInitialSyncTimeoutMs));
    } else {
      session = sessionForHandle(event.handle);
      if (session == nullptr) continue;
      session->connHandle = kNoConnection;
      session->state.link = insta360::State::Link::Scanning;
      session->state.recording = insta360::State::Recording::Unknown;
      session->state.recordingConfirmed = false;
      session->state.triggerPending = false;
      session->triggerTarget = Session::TriggerTarget::None;
      session->subscribedAtMs = 0;
      session->syncDeadlineMs = 0;
      session->diagnosticWritesRemaining = 0;
      session->syncConfirmed = false;
      session->syncFallbackApplied = false;
      session->subscriptionEnabled = false;
      if (session->state.power == insta360::State::Power::PoweringOff) {
        session->state.power = insta360::State::Power::Off;
        session->state.link = insta360::State::Link::Disconnected;
        session->state.powerCommandPending = false;
        session->state.powerCommandFailed = false;
      }
    }
  }

  const uint32_t now = millis();
  for (Session* session : sessions_) {
    if (session == nullptr) continue;
    if (session->connHandle != kNoConnection && session->subscriptionEnabled &&
        !session->syncConfirmed && !session->syncFallbackApplied &&
        deadlineReached(now,
                        session->subscribedAtMs + kSyncFallbackWindowMs)) {
      if (session->state.recording == insta360::State::Recording::Unknown &&
          session->state.photo == insta360::State::Photo::Unknown) {
        insta360::assumeVideoIdle(session->state);
      }
      session->syncFallbackApplied = true;
    }
    if (!session->syncConfirmed &&
        deadlineReached(now, session->syncDeadlineMs)) {
      diagnosticOutput().printf(
          "insta360_sync event=timeout handle=%u protocol=%s subscription=%u ce81_writes=%u\n",
          session->connHandle, remoteProtocolName(session->state.protocol),
          session->subscriptionEnabled ? 1 : 0, session->diagnosticWritesSeen);
      session->syncDeadlineMs = 0;
    }
    if (session->triggerRequested) {
      session->triggerRequested = false;
      const uint8_t* command =
          session->state.protocol == insta360::RemoteProtocol::Mini
              ? insta360::kMiniShutterCommand
              : insta360::kGpsShutterCommand;
      const bool ok = runtime_->notifyCommand(
          session->connHandle, command,
          sizeof(insta360::kGpsShutterCommand));
      session->state.lastTriggerFailed = !ok;
      if (ok) {
        ++session->state.triggerCount;
        session->commandDeadlineMs = now + kCommandTimeoutMs;
      } else {
        session->state.triggerPending = false;
        session->triggerTarget = Session::TriggerTarget::None;
      }
    }
    if (session->powerOffRequested) {
      session->powerOffRequested = false;
      const bool ok = runtime_->notifyCommand(
          session->connHandle, insta360::kPowerOffCommand,
          sizeof(insta360::kPowerOffCommand));
      if (ok) {
        session->state.power = insta360::State::Power::PoweringOff;
        session->commandDeadlineMs = now + kCommandTimeoutMs;
      } else {
        session->state.powerCommandPending = false;
        session->state.powerCommandFailed = true;
      }
    }
    if (session->powerOnRequested) {
      session->powerOnRequested = false;
      const bool ok = runtime_->startWake(session->state.deviceName,
                                          session->state.protocol);
      if (ok) {
        session->state.power = insta360::State::Power::PoweringOn;
        session->commandDeadlineMs = now + kWakeTimeoutMs;
      } else {
        diagnosticOutput().println(
            "insta360_wake event=rejected reason=invalid_camera_serial");
        session->state.power = insta360::State::Power::Off;
        session->state.powerCommandPending = false;
        session->state.powerCommandFailed = true;
      }
    }
    if ((session->state.triggerPending ||
         session->state.powerCommandPending) &&
        deadlineReached(now, session->commandDeadlineMs)) {
      if (session->state.triggerPending) {
        session->state.triggerPending = false;
        session->state.lastTriggerFailed = true;
        session->triggerTarget = Session::TriggerTarget::None;
      }
      if (session->state.powerCommandPending) {
        session->state.powerCommandPending = false;
        session->state.powerCommandFailed = true;
        if (session->state.power == insta360::State::Power::PoweringOn) {
          session->state.power = insta360::State::Power::Off;
        } else if (session->state.power ==
                   insta360::State::Power::PoweringOff) {
          session->state.power = insta360::State::Power::On;
        }
      }
      session->commandDeadlineMs = 0;
    }
  }
  runtime_->maintainWake();
  runtime_->consumeWakeTimeout();
  updateAdvertising();
  updateCameraScan();
  bool any = false;
  for (Session* session : sessions_) any |= session != nullptr;
  if (!any && runtime_->finishShutdown()) {
    delete runtime_;
    runtime_ = nullptr;
  }
}

void Insta360Driver::updateCameraScan() {
  if (runtime_ == nullptr) return;
  bool needsScan = false;
  for (Session* session : sessions_) {
    if (session != nullptr && session->connHandle == kNoConnection &&
        session->state.power != insta360::State::Power::Off) {
      needsScan = true;
      break;
    }
  }
  runtime_->setCameraScan(needsScan);
}

void Insta360Driver::updateAdvertising() {
  if (runtime_ == nullptr) return;
  for (Session* session : sessions_) {
    if (session != nullptr &&
        session->state.power == insta360::State::Power::PoweringOn) {
      runtime_->maintainWake();
      return;
    }
  }
  bool gpsNeeded = false;
  bool miniNeeded = false;
  for (Session* session : sessions_) {
    if (session == nullptr || session->connHandle != kNoConnection ||
        session->state.power == insta360::State::Power::Off) {
      continue;
    }
    if (session->state.protocol == insta360::RemoteProtocol::Mini) {
      miniNeeded = true;
    } else {
      gpsNeeded = true;
    }
  }
  if (gpsNeeded || miniNeeded) {
    runtime_->advertiseNormal(gpsNeeded, miniNeeded);
  } else {
    runtime_->stopAdvertising();
  }
}

CommandStatus Insta360Driver::dispatch(const DeviceCommand& command) {
  Session* session = sessionFor(command.instanceId);
  if (session == nullptr) return CommandStatus::Unavailable;

  if (command.type == CommandType::RecordStart ||
      command.type == CommandType::RecordStop) {
    if (session->connHandle == kNoConnection || !session->subscriptionEnabled ||
        (!session->syncConfirmed && !session->syncFallbackApplied) ||
        session->state.triggerPending || session->state.powerCommandPending) {
      return CommandStatus::Unavailable;
    }
    Session::TriggerTarget target = Session::TriggerTarget::None;
    if (command.type == CommandType::RecordStart) {
      if (insta360::canStopRecording(session->state)) {
        return CommandStatus::Succeeded;
      }
      if (!insta360::canStartRecording(session->state)) {
        return CommandStatus::Unavailable;
      }
      target = Session::TriggerTarget::Start;
    } else {
      if (session->state.recordingConfirmed &&
          insta360::canStartRecording(session->state)) {
        return CommandStatus::Succeeded;
      }
      if (!insta360::canStopRecording(session->state)) {
        return CommandStatus::Unavailable;
      }
      target = Session::TriggerTarget::Stop;
    }
    session->state.triggerPending = true;
    session->state.lastTriggerFailed = false;
    session->triggerRequested = true;
    session->triggerTarget = target;
    return CommandStatus::Succeeded;
  }

  if (command.type == CommandType::CameraPowerOff) {
    const bool photoBusy = session->state.photo != insta360::State::Photo::Unknown &&
                           session->state.photo != insta360::State::Photo::Idle;
    if (session->connHandle == kNoConnection || !session->subscriptionEnabled ||
        session->state.powerCommandPending || session->state.triggerPending ||
        photoBusy || !session->state.recordingConfirmed ||
        session->state.recording != insta360::State::Recording::Stopped) {
      return CommandStatus::Unavailable;
    }
    session->state.powerCommandPending = true;
    session->state.powerCommandFailed = false;
    session->powerOffRequested = true;
    return CommandStatus::Succeeded;
  }

  if (command.type == CommandType::CameraPowerOn) {
    if (session->connHandle != kNoConnection ||
        session->state.powerCommandPending) {
      return CommandStatus::Unavailable;
    }
    session->state.powerCommandPending = true;
    session->state.powerCommandFailed = false;
    session->powerOnRequested = true;
    return CommandStatus::Succeeded;
  }

  if (command.type == CommandType::ForgetPairing) {
    session->paired = false;
    session->pairingChanged = true;
    session->address[0] = '\0';
    return CommandStatus::Succeeded;
  }
  return CommandStatus::Unsupported;
}

DeviceRuntimeState Insta360Driver::runtimeState(InstanceId id) const {
  DeviceRuntimeState runtime;
  const Session* session = sessionFor(id);
  if (session == nullptr) return runtime;
  if (session->state.link == insta360::State::Link::Connected) {
    runtime.link = LinkState::Connected;
  } else if (session->state.link == insta360::State::Link::Scanning) {
    runtime.link = LinkState::Scanning;
  } else {
    runtime.link = LinkState::Disconnected;
  }
  runtime.protocolReady =
      session->connHandle != kNoConnection && session->subscriptionEnabled &&
      (session->syncConfirmed || session->syncFallbackApplied);
  runtime.commandPending = session->state.triggerPending ||
                           session->state.powerCommandPending;
  runtime.commandFailed = session->state.lastTriggerFailed ||
                          session->state.powerCommandFailed;
  runtime.recordingConfirmed = session->state.recordingConfirmed;
  runtime.recording = session->state.recording ==
                      insta360::State::Recording::Recording;
  if (session->state.recordingConfirmed) {
    runtime.quality = StateQuality::Confirmed;
  } else if (session->connHandle != kNoConnection &&
             session->state.recording != insta360::State::Recording::Unknown) {
    runtime.quality = StateQuality::Optimistic;
  }
  return runtime;
}

const void* Insta360Driver::specializedState(InstanceId id) const {
  const Session* session = sessionFor(id);
  return session != nullptr ? &session->state : nullptr;
}

void Insta360Driver::forgetPairing(const DeviceRecord&) {}
bool Insta360Driver::cancelOnboarding(const DeviceRecord&) { return true; }

bool Insta360Driver::consumePairingUpdate(InstanceId id, DeviceRecord& record) {
  Session* session = sessionFor(id);
  if (session == nullptr ||
      (!session->pairingChanged && !session->metadataRepairPending)) {
    return false;
  }
  if (session->pairingChanged) {
    session->pairingChanged = false;
    record.paired = session->paired;
    record.bleAddressType = session->addressType;
    std::strncpy(record.bleAddress, session->address,
                 sizeof(record.bleAddress) - 1);
    record.bleAddress[sizeof(record.bleAddress) - 1] = '\0';
    std::strncpy(record.bleName, session->state.deviceName,
                 sizeof(record.bleName) - 1);
    record.bleName[sizeof(record.bleName) - 1] = '\0';
  }
  session->metadataRepairPending = false;
  if (insta360::isGenericDisplayName(record.displayName)) {
    char canonical[kDeviceNameCapacity] = "";
    if (insta360::canonicalDisplayName(record.bleName, canonical,
                                       sizeof(canonical))) {
      std::strncpy(record.displayName, canonical,
                   sizeof(record.displayName) - 1);
      record.displayName[sizeof(record.displayName) - 1] = '\0';
    }
  }
  return true;
}

}  // namespace studio
