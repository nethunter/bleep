#include "devices/zhiyun_light/client.h"

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <esp_random.h>

#include <cmath>
#include <cstring>
#include <new>

#include "core/ble/ble_runtime.h"
#include "core/ble/ble_timing.h"
#include "core/preferences_store.h"
#include "core/mesh/mesh_repository.h"
#include "devices/zhiyun_light/ble_match.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"

#if ARDUINO_USB_CDC_ON_BOOT
#define ZHIYUN_LIGHT_LOG Serial0
#else
#define ZHIYUN_LIGHT_LOG Serial
#endif

namespace zhiyun_light {
namespace {

constexpr size_t kMaxMolusClients = 4;
ZhiyunLightClient* gNotifyClients[kMaxMolusClients] = {};
uint16_t gSharedSequence = 2;

void notifyTrampoline(NimBLERemoteCharacteristic* characteristic, uint8_t* data,
                      size_t length, bool) {
  for (ZhiyunLightClient* client : gNotifyClients) {
    if (client != nullptr && client->ownsNotifyCharacteristic(characteristic)) {
      client->onNotifyBytes(data, length);
    }
  }
}

void registerNotifyClient(ZhiyunLightClient* client) {
  for (ZhiyunLightClient*& slot : gNotifyClients) {
    if (slot == client) return;
    if (slot == nullptr) {
      slot = client;
      return;
    }
  }
}

void unregisterNotifyClient(ZhiyunLightClient* client) {
  for (ZhiyunLightClient*& slot : gNotifyClients) {
    if (slot == client) slot = nullptr;
  }
}

}  // namespace

bool ZhiyunLightClient::begin() {
  if (initialized_) return true;
  if (notifyStream_ == nullptr) notifyStream_ = xStreamBufferCreate(512, 1);
  if (notifyStream_ == nullptr) return false;
  studio::ble::ConnectPolicy policy;
  policy.connectTimeoutMs = 4000;
  policy.connectWatchdogMs = 7000;
  policy.directAttemptsBeforeScan = kDirectAttemptsBeforeScan;
  policy.security = studio::ble::SecurityPolicy::None;
  policy.diagnosticTag = "zhiyun_light";
  linkHandle_ = studio::ble::bleCentral().acquire(*this, policy);
  initialized_ = linkHandle_ != studio::ble::kInvalidLinkHandle;
  if (!initialized_) {
    vStreamBufferDelete(static_cast<StreamBufferHandle_t>(notifyStream_));
    notifyStream_ = nullptr;
    return false;
  }
  registerNotifyClient(this);
  return true;
}

bool ZhiyunLightClient::beginShared() {
  if (initialized_ && sharedTransport_) return true;
  if (notifyStream_ == nullptr) notifyStream_ = xStreamBufferCreate(512, 1);
  initialized_ = notifyStream_ != nullptr;
  if (!initialized_) return false;
  sharedTransport_ = true;
  registerNotifyClient(this);
  return true;
}

void ZhiyunLightClient::prepareActivation(studio::InstanceId instanceId,
                                   const char* address, uint8_t addressType,
                                   const char* name, bool paired) {
  instanceId_ = instanceId;
  connectRequested_ = initialized_;
  haveTarget_ = paired && address != nullptr && address[0] != '\0';
  targetAddress_[0] = '\0';
  targetName_[0] = '\0';
  ignoredAddressCount_ = 0;
  candidates_.clear();
  targetAddressType_ = addressType;
  if (haveTarget_) {
    std::strncpy(targetAddress_, address, sizeof(targetAddress_) - 1);
    targetAddress_[sizeof(targetAddress_) - 1] = '\0';
  }
  if (name != nullptr) {
    std::strncpy(targetName_, name, sizeof(targetName_) - 1);
    targetName_[sizeof(targetName_) - 1] = '\0';
  }
  state_.hasSavedDevice = haveTarget_;
  state_.model = modelFromName(targetName_);
  std::strncpy(state_.deviceName, targetName_, sizeof(state_.deviceName) - 1);
  state_.deviceName[sizeof(state_.deviceName) - 1] = '\0';
  state_.error[0] = '\0';
  state_.lastCommandFailed = false;
  state_.brightnessLimited = false;
  state_.maxBrightness = 100;
}

bool ZhiyunLightClient::activate(studio::InstanceId instanceId, const char* address,
                          uint8_t addressType, const char* name, bool paired) {
  sharedTransport_ = false;
  if (!begin()) return false;
  prepareActivation(instanceId, address, addressType, name, paired);
  routingSelector_ = 0;
  if (loadMesh()) {
    const studio::mesh::NodeRecord* node =
        studio::mesh::findNode(studio::mesh::repository().data(), instanceId);
    if (node != nullptr && node->routingSelector != 0xff) {
      routingSelector_ = node->routingSelector;
    }
  }
  if (!connectRequested_) return false;
  if (haveTarget_) beginConnect();
  else beginScan();
  return true;
}

bool ZhiyunLightClient::activateShared(studio::InstanceId instanceId,
                                const char* address, uint8_t addressType,
                                const char* name, bool paired) {
  if (!beginShared()) return false;
  prepareActivation(instanceId, address, addressType, name, paired);
  routingSelector_ = 0;
  if (loadMesh()) {
    const studio::mesh::NodeRecord* node =
        studio::mesh::findNode(studio::mesh::repository().data(), instanceId);
    if (node != nullptr && node->routingSelector != 0xff) {
      routingSelector_ = node->routingSelector;
    }
  }
  state_.link = ZhiyunLightState::Link::Connecting;
  state_.phase = ZhiyunLightState::Phase::Idle;
  return true;
}

bool ZhiyunLightClient::attachShared(void* nativeClient,
                              studio::ble::LinkHandle link,
                              SharedGatewayCache* cache,
                              uint32_t generation) {
  if (!sharedTransport_ || nativeClient == nullptr ||
      link == studio::ble::kInvalidLinkHandle) return false;
  NimBLEClient* client = static_cast<NimBLEClient*>(nativeClient);
  sharedCache_ = cache;
  sharedCacheGeneration_ = generation;
  quickSharedProbe_ = false;
  if (client_ == client && state_.phase == ZhiyunLightState::Phase::Ready) return true;
  client_ = client;
  linkHandle_ = link;
  setupPending_ = false;
  awaitingResponse_ = false;
  verifyAtMs_ = 0;
  operation_ = Operation::None;
  pendingRequest_ = {};
  return client_->isConnected() && completeConnect();
}

bool ZhiyunLightClient::retrySharedInit(SharedGatewayCache* cache) {
  if (!sharedTransport_ || client_ == nullptr || !client_->isConnected() ||
      writeCharacteristic_ == nullptr || notifyCharacteristic_ == nullptr ||
      busBusy()) {
    return false;
  }
  if (cache != nullptr) sharedCache_ = cache;
  quickSharedProbe_ = true;
  scanner_.reset();
  awaitingResponse_ = false;
  verifyAtMs_ = 0;
  initializationReadyAtMs_ = 0;
  operation_ = Operation::Initialize;
  step_ = (sharedCache_ != nullptr && sharedCache_->gatewayQueried) ? 3 : 0;
  state_.link = ZhiyunLightState::Link::Connected;
  state_.phase = ZhiyunLightState::Phase::Initializing;
  state_.error[0] = '\0';
  if (!sendInitializationStep()) {
    operation_ = Operation::None;
    state_.phase = ZhiyunLightState::Phase::Failed;
    return false;
  }
  return true;
}

void ZhiyunLightClient::detachShared() {
  if (!sharedTransport_) return;
  client_ = nullptr;
  writeCharacteristic_ = nullptr;
  notifyCharacteristic_ = nullptr;
  sharedCache_ = nullptr;
  sharedCacheGeneration_ = 0xffffffffu;
  quickSharedProbe_ = false;
  awaitingResponse_ = false;
  verifyAtMs_ = 0;
  operation_ = Operation::None;
  pendingRequest_ = {};
  initializationReadyAtMs_ = 0;
  state_.link = ZhiyunLightState::Link::Disconnected;
  state_.phase = ZhiyunLightState::Phase::Idle;
  state_.commandPending = false;
  linkHandle_ = studio::ble::kInvalidLinkHandle;
}

void ZhiyunLightClient::cancelPendingCommand() {
  powerOnAfterLook_ = false;
  awaitingResponse_ = false;
  operation_ = Operation::None;
  pendingRequest_ = {};
  verifyAtMs_ = 0;
  responseDeadlineMs_ = 0;
  verificationAttempts_ = 0;
  state_.commandPending = false;
  state_.lastCommandFailed = false;
  state_.verificationField = 0;
  state_.error[0] = '\0';
}

bool ZhiyunLightClient::resumeConnection() {
  if (!initialized_ || sharedTransport_) return false;
  connectRequested_ = true;
  state_.error[0] = '\0';
  state_.lastCommandFailed = false;
  const studio::ble::LinkPhase phase =
      studio::ble::bleCentral().phase(linkHandle_);
  if (protocolReady()) return true;
  if (state_.hasSavedDevice && haveTarget_) {
    if (state_.link != ZhiyunLightState::Link::Connected)
      state_.link = ZhiyunLightState::Link::Connecting;
    if (state_.phase == ZhiyunLightState::Phase::Failed)
      state_.phase = ZhiyunLightState::Phase::Idle;
    if (phase == studio::ble::LinkPhase::Idle) beginConnect();
    return true;
  }
  startScan();
  return true;
}

void ZhiyunLightClient::deactivate() {
  discardProvisioningSnapshot();
  connectRequested_ = false;
  if (!sharedTransport_ && linkHandle_ != studio::ble::kInvalidLinkHandle)
    studio::ble::bleCentral().release(linkHandle_);
  linkHandle_ = studio::ble::kInvalidLinkHandle;
  initialized_ = false;
  sharedTransport_ = false;
  client_ = nullptr;
  writeCharacteristic_ = nullptr;
  notifyCharacteristic_ = nullptr;
  provisioningIn_ = nullptr;
  provisioningOut_ = nullptr;
  unregisterNotifyClient(this);
  if (notifyStream_ != nullptr) {
    vStreamBufferDelete(static_cast<StreamBufferHandle_t>(notifyStream_));
    notifyStream_ = nullptr;
  }
  setupPending_ = false;
  awaitingResponse_ = false;
  verifyAtMs_ = 0;
  operation_ = Operation::None;
  pendingRequest_ = {};
  sharedCache_ = nullptr;
  sharedCacheGeneration_ = 0xffffffffu;
  quickSharedProbe_ = false;
  provisioner_.cancel();
  provisioningDeadlineMs_ = 0;
  initializationReadyAtMs_ = 0;
  provisioningLink_ = false;
  scanAfterProvision_ = false;
  provisioningLength_ = 0;
  scanner_.reset();
  state_.link = ZhiyunLightState::Link::Disconnected;
  state_.phase = ZhiyunLightState::Phase::Idle;
  state_.commandPending = false;
  instanceId_ = studio::kInvalidInstanceId;
}

void ZhiyunLightClient::loop() {
  drainNotifications();
  if (!connectRequested_) return;
  const uint32_t now = millis();
  if (state_.phase == ZhiyunLightState::Phase::ReadingState &&
      initializationReadyAtMs_ != 0 &&
      static_cast<int32_t>(now - initializationReadyAtMs_) >= 0) {
    initializationReadyAtMs_ = 0;
    markInitializationReady();
  }
  if (setupPending_ && static_cast<int32_t>(now - setupAtMs_) >= 0) {
    setupPending_ = false;
    if (client_ == nullptr || !client_->isConnected() || !completeConnect()) {
      if (!state_.hasSavedDevice) {
        returnToOnboardingPicker("Zhiyun setup failed");
        return;
      }
      state_.phase = ZhiyunLightState::Phase::Failed;
      std::strncpy(state_.error, "Zhiyun setup failed",
                   sizeof(state_.error) - 1);
      state_.error[sizeof(state_.error) - 1] = '\0';
      markProtocolFailed();
      return;
    }
  }
  if (state_.phase == ZhiyunLightState::Phase::Provisioning &&
      provisioningDeadlineMs_ != 0 &&
      static_cast<int32_t>(now - provisioningDeadlineMs_) >= 0) {
    provisioningDeadlineMs_ = 0;
    provisioner_.cancel();
    if (!state_.hasSavedDevice) {
      returnToOnboardingPicker("Provisioning timeout");
      return;
    }
    state_.phase = ZhiyunLightState::Phase::Failed;
    std::strncpy(state_.error, "Provisioning timeout",
                 sizeof(state_.error) - 1);
    state_.error[sizeof(state_.error) - 1] = '\0';
    markProtocolFailed();
    return;
  }
  if (awaitingResponse_ &&
      static_cast<int32_t>(now - responseDeadlineMs_) >= 0) {
    ZHIYUN_LIGHT_LOG.printf(
        "zhiyun_light event=response_timeout instance=%lu operation=%u "
        "step=%u command=0x%04x selector=%u shared=%u\n",
        static_cast<unsigned long>(instanceId_),
        static_cast<unsigned>(operation_), step_, expectedCommand_, selector(),
        sharedTransport_ ? 1u : 0u);
    if (operation_ == Operation::Initialize) {
      operation_ = Operation::None;
      awaitingResponse_ = false;
      quickSharedProbe_ = false;
      if (onboardingSelectionActive_) {
        returnToOnboardingPicker("Initialization timeout");
        return;
      }
      state_.phase = ZhiyunLightState::Phase::Failed;
      std::strncpy(state_.error, "Initialization timeout",
                   sizeof(state_.error) - 1);
      state_.error[sizeof(state_.error) - 1] = '\0';
      markProtocolFailed();
      return;
    }
    awaitingResponse_ = false;
    // One routed reply is occasionally dropped on the shared gateway. Re-issue
    // the read-back a bounded number of times before reporting failure, so a
    // single lost notification does not fail an otherwise applied command.
    if (retryVerification(true)) return;
    finishCommand(false, "No state confirmation");
  }
  if (state_.commandPending && !awaitingResponse_ && verifyAtMs_ != 0 &&
      static_cast<int32_t>(now - verifyAtMs_) >= 0) {
    verifyAtMs_ = 0;
    if (!sendVerificationStep()) finishCommand(false, "Readback failed");
  }
}

bool ZhiyunLightClient::protocolReady() const {
  return linkHandle_ != studio::ble::kInvalidLinkHandle &&
         state_.phase == ZhiyunLightState::Phase::Ready &&
         (sharedTransport_ ||
          studio::ble::bleCentral().protocolReady(linkHandle_));
}

bool ZhiyunLightClient::busBusy() const {
  return operation_ != Operation::None || awaitingResponse_ ||
         verifyAtMs_ != 0 || initializationReadyAtMs_ != 0;
}

bool ZhiyunLightClient::hasQueuedCommand() const {
  return pendingRequest_.kind != PendingKind::None;
}

bool ZhiyunLightClient::startQueuedCommand() {
  if (pendingRequest_.kind == PendingKind::None || busBusy()) return false;
  const PendingRequest req = pendingRequest_;
  pendingRequest_ = {};
  if (!protocolReady()) {
    finishCommand(false, "Light unavailable");
    return false;
  }
  bool started = false;
  switch (req.kind) {
    case PendingKind::Power:
      started = executePower(req.power);
      break;
    case PendingKind::Cct:
      started = executeCct(req.kelvin, req.brightness, req.powerOnAfterLook);
      break;
    case PendingKind::Rgb:
      started = executeRgb(req.rgb, req.brightness, req.powerOnAfterLook);
      break;
    case PendingKind::Refresh:
      started = executeRefresh();
      break;
    case PendingKind::None:
      return false;
  }
  if (!started) {
    finishCommand(false, "Write failed");
    return false;
  }
  return true;
}

bool ZhiyunLightClient::ownsNotifyCharacteristic(
    const NimBLERemoteCharacteristic* characteristic) const {
  return characteristic != nullptr &&
         (characteristic == notifyCharacteristic_ ||
          characteristic == provisioningOut_);
}

const char* ZhiyunLightClient::identityMarker() const {
  return state_.model == MolusModel::X60Rgb ? "plx104" : "pl105";
}

uint16_t ZhiyunLightClient::nextSequence() {
  if (sharedTransport_) {
    const uint16_t result = gSharedSequence;
    ++gSharedSequence;
    if (gSharedSequence == 0) gSharedSequence = 1;
    return result;
  }
  const uint16_t result = sequence_;
  ++sequence_;
  if (sequence_ == 0) sequence_ = 1;
  return result;
}

void ZhiyunLightClient::markProtocolReady() {
  if (!sharedTransport_) studio::ble::bleCentral().markProtocolReady(linkHandle_);
}

void ZhiyunLightClient::markProtocolFailed() {
  if (!sharedTransport_) studio::ble::bleCentral().markProtocolFailed(linkHandle_);
}

bool ZhiyunLightClient::writeFrame(const FrameBytes& frame) {
  return writeCharacteristic_ != nullptr && frame.length > 0 &&
         writeCharacteristic_->writeValue(frame.bytes, frame.length, false);
}

bool ZhiyunLightClient::sendQuery(uint16_t command, const uint8_t* payload,
                           size_t payloadLength) {
  const uint16_t sequence = nextSequence();
  const FrameBytes frame = payload == nullptr
                               ? buildReadRequest(sequence, command, selector())
                               : buildRequest(sequence, command, payload,
                                              payloadLength);
  if (!writeFrame(frame)) return false;
  expectedSequence_ = sequence;
  expectedCommand_ = command;
  awaitingResponse_ = true;
  // Initialization has no external deadline, but a state read-back competes
  // with the scene runner's action budget. Routed replies arrive well inside
  // 900 ms, so a shorter deadline buys retries instead of one long stall.
  const uint32_t timeoutMs =
      operation_ == Operation::Initialize
          ? (quickSharedProbe_ ? 1200u : 2000u)
          : 900u;
  responseDeadlineMs_ = millis() + timeoutMs;
  return true;
}

bool ZhiyunLightClient::sendInitializationStep() {
  static constexpr uint16_t x100Commands[] = {
      kCommandIdentity, kCommandFirmware, kCommandStatus, kCommandMode,
      kCommandBrightness, kCommandCct, kCommandPower,
  };
  static constexpr uint16_t x60Commands[] = {
      kCommandIdentity, kCommandFirmware, kCommandStatus, kCommandMode,
      kCommandCct, kCommandPower, kCommandBrightness,
  };
  if (step_ >= sizeof(x100Commands) / sizeof(x100Commands[0])) return false;
  const uint16_t* commands =
      state_.model == MolusModel::X60Rgb ? x60Commands : x100Commands;
  if (step_ <= 2) {
    const uint16_t sequence = nextSequence();
    const FrameBytes frame = buildRequest(sequence, commands[step_], nullptr, 0);
    if (!writeFrame(frame)) return false;
    expectedSequence_ = sequence;
    expectedCommand_ = commands[step_];
    awaitingResponse_ = true;
    responseDeadlineMs_ = millis() + 2000;
    if (sharedTransport_) {
      ZHIYUN_LIGHT_LOG.printf(
          "zhiyun_light event=init_send instance=%lu step=%u command=0x%04x "
          "sequence=%u selector=%u\n",
          static_cast<unsigned long>(instanceId_), step_, commands[step_],
          sequence, selector());
    }
    return true;
  }
  if (step_ == 3) {
    const uint8_t modePayload[] = {selector(), 0x80, 0x00, 0x00};
    const bool sent = sendQuery(kCommandMode, modePayload, sizeof(modePayload));
    if (sent && sharedTransport_) {
      ZHIYUN_LIGHT_LOG.printf(
          "zhiyun_light event=init_send instance=%lu step=%u command=0x%04x "
          "sequence=%u selector=%u\n",
          static_cast<unsigned long>(instanceId_), step_, kCommandMode,
          expectedSequence_, selector());
    }
    return sent;
  }
  const bool sent = sendQuery(commands[step_]);
  if (sent && sharedTransport_) {
    ZHIYUN_LIGHT_LOG.printf(
        "zhiyun_light event=init_send instance=%lu step=%u command=0x%04x "
        "sequence=%u selector=%u\n",
        static_cast<unsigned long>(instanceId_), step_, commands[step_],
        expectedSequence_, selector());
  }
  return sent;
}

bool ZhiyunLightClient::completeConnect() {
  if (provisioningLink_) return setupProvisioning();
  const uint32_t started = millis();
  bool reusedCachedHandles = false;
  if (sharedTransport_ && sharedCache_ != nullptr &&
      sharedCache_->nativeClient == client_ &&
      sharedCache_->generation == sharedCacheGeneration_ &&
      sharedCache_->writeCharacteristic != nullptr &&
      sharedCache_->notifyCharacteristic != nullptr) {
    writeCharacteristic_ = static_cast<NimBLERemoteCharacteristic*>(
        sharedCache_->writeCharacteristic);
    notifyCharacteristic_ = static_cast<NimBLERemoteCharacteristic*>(
        sharedCache_->notifyCharacteristic);
    reusedCachedHandles = true;
  } else {
    NimBLERemoteService* service =
        client_->getService(NimBLEUUID(kControlServiceUuid));
    if (service == nullptr) return false;
    writeCharacteristic_ =
        service->getCharacteristic(NimBLEUUID(kWriteCharacteristicUuid));
    notifyCharacteristic_ =
        service->getCharacteristic(NimBLEUUID(kNotifyCharacteristicUuid));
    if (writeCharacteristic_ == nullptr || notifyCharacteristic_ == nullptr ||
        !notifyCharacteristic_->subscribe(true, notifyTrampoline, true)) {
      writeCharacteristic_ = nullptr;
      notifyCharacteristic_ = nullptr;
      return false;
    }
    if (sharedTransport_ && sharedCache_ != nullptr) {
      sharedCache_->nativeClient = client_;
      sharedCache_->generation = sharedCacheGeneration_;
      sharedCache_->writeCharacteristic = writeCharacteristic_;
      sharedCache_->notifyCharacteristic = notifyCharacteristic_;
      sharedCache_->gatewayQueried = false;
    }
  }
  scanner_.reset();
  sequence_ = 2;
  step_ = (sharedTransport_ && sharedCache_ != nullptr &&
           sharedCache_->gatewayQueried)
              ? 3
              : 0;
  operation_ = Operation::Initialize;
  state_.link = ZhiyunLightState::Link::Connected;
  state_.phase = ZhiyunLightState::Phase::Initializing;
  studio::ble::logTiming(
      "zhiyun_light", linkHandle_,
      reusedCachedHandles ? "gatt_setup_cached" : "gatt_setup",
      millis() - started,
      millis() - studio::ble::bleCentral().timingStartedAt(linkHandle_), "ok");
  return sendInitializationStep();
}

bool ZhiyunLightClient::loadMesh() {
  return studio::mesh::repository().begin();
}

bool ZhiyunLightClient::setupProvisioning() {
  NimBLERemoteService* service = client_->getService(
      NimBLEUUID("00001827-0000-1000-8000-00805f9b34fb"));
  if (service == nullptr) return false;
  provisioningIn_ = service->getCharacteristic(
      NimBLEUUID("00002adb-0000-1000-8000-00805f9b34fb"));
  provisioningOut_ = service->getCharacteristic(
      NimBLEUUID("00002adc-0000-1000-8000-00805f9b34fb"));
  if (provisioningIn_ == nullptr || provisioningOut_ == nullptr ||
      !provisioningOut_->subscribe(true, notifyTrampoline, true) || !loadMesh()) {
    provisioningIn_ = nullptr;
    provisioningOut_ = nullptr;
    return false;
  }
  provisioningLength_ = 0;
  state_.link = ZhiyunLightState::Link::Connected;
  state_.phase = ZhiyunLightState::Phase::Provisioning;
  provisioningDeadlineMs_ = millis() + 30000;
  studio::mesh::StoreData& meshData = studio::mesh::repository().data();
  return provisioner_.begin(meshData.network.networkKey,
                            meshData.network.ivIndex,
                            meshData.network.nextUnicastAddress, *this);
}

bool ZhiyunLightClient::sendProvisioningPdu(const uint8_t* pdu, size_t length) {
  if (provisioningIn_ == nullptr || pdu == nullptr || length + 1 > 80)
    return false;
  uint8_t wrapped[80] = {0x03};
  std::memcpy(wrapped + 1, pdu, length);
  return provisioningIn_->writeValue(wrapped, length + 1, false);
}

bool ZhiyunLightClient::finishProvisioning() {
  if (!provisioner_.complete() || instanceId_ == studio::kInvalidInstanceId)
    return false;
  studio::mesh::StoreData& meshData = studio::mesh::repository().data();
  // Heap-allocate the rollback snapshot instead of copying ~1.8 KB onto loop().
  studio::mesh::StoreData* snapshot =
      new (std::nothrow) studio::mesh::StoreData(meshData);
  if (snapshot == nullptr) return false;
  studio::mesh::NodeRecord node;
  node.instanceId = instanceId_;
  node.model = studio::DriverId::ZhiyunLight;
  node.unicastAddress = meshData.network.nextUnicastAddress;
  node.elementCount = provisioner_.elementCount();
  node.configured = true;
  node.routingSelector =
      studio::mesh::nextZhiyunRoutingSelector(meshData);
  if (node.routingSelector == 0xff) {
    delete snapshot;
    return false;
  }
  std::memcpy(node.deviceKey, provisioner_.deviceKey(), sizeof(node.deviceKey));
  std::strncpy(node.bleAddress, targetAddress_, sizeof(node.bleAddress) - 1);
  node.bleAddress[sizeof(node.bleAddress) - 1] = '\0';
  node.bleAddressType = targetAddressType_;
  if (node.unicastAddress > 0x7fff - node.elementCount ||
      !studio::mesh::upsertNode(meshData, node)) {
    delete snapshot;
    return false;
  }
  meshData.network.nextUnicastAddress =
      static_cast<uint16_t>(node.unicastAddress + node.elementCount);
  if (!studio::mesh::repository().save()) {
    meshData = *snapshot;
    delete snapshot;
    return false;
  }
  delete provisioningSnapshot_;
  provisioningSnapshot_ = snapshot;
  routingSelector_ = node.routingSelector;
  provisioner_.cancel();
  provisioningDeadlineMs_ = 0;
  provisioningIn_ = nullptr;
  provisioningOut_ = nullptr;
  provisioningLink_ = false;
  scanAfterProvision_ = true;
  haveTarget_ = false;
  state_.phase = ZhiyunLightState::Phase::Initializing;
  studio::ble::bleCentral().disconnect(linkHandle_, false);
  return true;
}

void ZhiyunLightClient::handleProvisioningBytes(const uint8_t* data, size_t length) {
  if (data == nullptr || length == 0 ||
      length > sizeof(provisioningBytes_) - provisioningLength_) {
    returnToOnboardingPicker("Provisioning data overflow");
    return;
  }
  std::memcpy(provisioningBytes_ + provisioningLength_, data, length);
  provisioningLength_ += length;
  while (provisioningLength_ >= 2) {
    if (provisioningBytes_[0] != 0x03) {
      std::memmove(provisioningBytes_, provisioningBytes_ + 1,
                   --provisioningLength_);
      continue;
    }
    size_t pduLength = 0;
    switch (provisioningBytes_[1]) {
      case 0x01: pduLength = 12; break;
      case 0x03: pduLength = 65; break;
      case 0x05:
      case 0x06: pduLength = 17; break;
      case 0x08: pduLength = 1; break;
      case 0x09: pduLength = 2; break;
      default: pduLength = 0; break;
    }
    if (pduLength == 0) {
      std::memmove(provisioningBytes_, provisioningBytes_ + 1,
                   --provisioningLength_);
      continue;
    }
    const size_t wrappedLength = pduLength + 1;
    if (provisioningLength_ < wrappedLength) return;
    const bool handled = provisioner_.handle(provisioningBytes_ + 1, pduLength);
    provisioningLength_ -= wrappedLength;
    std::memmove(provisioningBytes_, provisioningBytes_ + wrappedLength,
                 provisioningLength_);
    if (!handled || (provisioner_.complete() && !finishProvisioning())) {
      returnToOnboardingPicker("Provisioning failed");
      return;
    }
  }
}

void ZhiyunLightClient::handleFrame(const ParsedFrame& frame) {
  if (sharedTransport_ && state_.commandPending) {
    ZHIYUN_LIGHT_LOG.printf(
        "zhiyun_light event=command_frame instance=%lu response=%u "
        "sequence=%u command=0x%04x awaiting=%u expected_sequence=%u "
        "expected_command=0x%04x payload=",
        static_cast<unsigned long>(instanceId_), frame.response ? 1u : 0u,
        frame.sequence, frame.command, awaitingResponse_ ? 1u : 0u,
        expectedSequence_, expectedCommand_);
    for (size_t i = 0; i < frame.payloadLength; ++i) {
      ZHIYUN_LIGHT_LOG.printf("%02x", frame.payload[i]);
    }
    ZHIYUN_LIGHT_LOG.println();
  }
  if (!frame.response || !awaitingResponse_ ||
      frame.sequence != expectedSequence_ || frame.command != expectedCommand_) {
    return;
  }
  awaitingResponse_ = false;
  if (operation_ == Operation::Initialize) {
    if (sharedTransport_) {
      ZHIYUN_LIGHT_LOG.printf(
          "zhiyun_light event=init_response instance=%lu step=%u "
          "command=0x%04x sequence=%u selector=%u\n",
          static_cast<unsigned long>(instanceId_), step_, frame.command,
          frame.sequence, selector());
    }
    bool valid = true;
    if (step_ == 0) {
      valid = sharedTransport_
                  ? (identityContains(frame, "pl105") ||
                     identityContains(frame, "plx104"))
                  : identityContains(frame, identityMarker());
    }
    else if (frame.command == kCommandBrightness)
      valid = parseBrightness(frame, state_.brightness, selector());
    else if (frame.command == kCommandCct)
      valid = parseCct(frame, state_.kelvin, selector());
    else if (frame.command == kCommandPower)
      valid = parsePower(frame, state_.on, selector());
    if (!valid) {
      operation_ = Operation::None;
      quickSharedProbe_ = false;
      ZHIYUN_LIGHT_LOG.printf(
          "zhiyun_light event=unexpected_response instance=%lu step=%u "
          "command=0x%04x selector=%u payload=",
          static_cast<unsigned long>(instanceId_), step_, frame.command,
          selector());
      for (size_t i = 0; i < frame.payloadLength; ++i) {
        ZHIYUN_LIGHT_LOG.printf("%02x", frame.payload[i]);
      }
      ZHIYUN_LIGHT_LOG.println();
      if (onboardingSelectionActive_) {
        returnToOnboardingPicker("Unexpected Zhiyun response");
        return;
      }
      state_.phase = ZhiyunLightState::Phase::Failed;
      std::strncpy(state_.error, "Unexpected Zhiyun response",
                   sizeof(state_.error) - 1);
      state_.error[sizeof(state_.error) - 1] = '\0';
      markProtocolFailed();
      return;
    }
    ++step_;
    if (step_ == 3 && sharedTransport_ && sharedCache_ != nullptr) {
      sharedCache_->gatewayQueried = true;
    }
    if (step_ == 7) finishInitialization();
    else if (!sendInitializationStep()) {
      operation_ = Operation::None;
      quickSharedProbe_ = false;
      if (onboardingSelectionActive_) {
        returnToOnboardingPicker("Initialization write failed");
        return;
      }
      state_.phase = ZhiyunLightState::Phase::Failed;
      std::strncpy(state_.error, "Initialization write failed",
                   sizeof(state_.error) - 1);
      state_.error[sizeof(state_.error) - 1] = '\0';
      markProtocolFailed();
    }
    return;
  }

  bool valid = false;
  if (operation_ == Operation::Power) {
    bool actual = false;
    valid = parsePower(frame, actual, selector()) && actual == desiredPower_;
    if (valid) state_.on = actual;
  } else if (operation_ == Operation::Cct) {
    if (step_ == 0) {
      float actual = 0.0f;
      const bool parsed = parseBrightness(frame, actual, selector());
      bool clamped = false;
      valid = parsed && std::fabs(actual - desiredBrightness_) <= 0.05f;
      state_.verificationField = 1;
      state_.readbackBrightness = actual;
      if (parsed && !valid) {
        clamped = noteBrightnessLimit(actual);
        if (clamped) valid = true;
      }
      if (valid) {
        state_.brightness = actual;
        if (!clamped) {
          state_.brightnessLimited = false;
          if (actual > state_.maxBrightness) {
            state_.maxBrightness = static_cast<uint8_t>(actual + 0.5f);
          }
        }
        step_ = 1;
        verificationAttempts_ = 0;
        state_.verificationField = 2;
        const uint16_t sequence = nextSequence();
        if (!writeFrame(buildCctWrite(sequence, desiredKelvin_, selector()))) {
          finishCommand(false, "CCT write failed");
        } else {
          verifyAtMs_ = millis() + verificationDelayMs();
        }
        return;
      }
    } else {
      uint16_t actual = 0;
      valid = parseCct(frame, actual, selector()) && actual == desiredKelvin_;
      state_.readbackKelvin = actual;
      if (valid) {
        state_.kelvin = actual;
        state_.mode = ZhiyunLightState::Mode::Cct;
      }
    }
    if (!valid && retryVerification()) return;
  } else if (operation_ == Operation::Rgb) {
    if (step_ == 0) {
      float actual = 0.0f;
      // Hue and saturation are whole-degree/percent writes; allow half a unit
      // so a float round trip through the fixture still matches.
      valid = parseHue(frame, actual, selector(), false) &&
              std::fabs(actual - desiredHue_) <= 0.5f;
      state_.verificationField = 3;
      state_.readbackHue = static_cast<uint16_t>(actual + 0.5f);
      if (valid) state_.hue = state_.readbackHue;
    } else if (step_ == 1) {
      float actual = 0.0f;
      valid = parseSaturation(frame, actual, selector(), false) &&
              std::fabs(actual - desiredSaturation_) <= 0.5f;
      state_.verificationField = 4;
      state_.readbackSaturation = static_cast<uint8_t>(actual + 0.5f);
      if (valid) state_.saturation = state_.readbackSaturation;
    } else {
      float actual = 0.0f;
      const bool parsed = parseBrightness(frame, actual, selector());
      bool clamped = false;
      valid = parsed && std::fabs(actual - desiredBrightness_) <= 0.05f;
      state_.verificationField = 1;
      state_.readbackBrightness = actual;
      if (parsed && !valid) {
        clamped = noteBrightnessLimit(actual);
        if (clamped) valid = true;
      }
      if (valid) {
        state_.brightness = actual;
        if (!clamped) {
          state_.brightnessLimited = false;
          if (actual > state_.maxBrightness) {
            state_.maxBrightness = static_cast<uint8_t>(actual + 0.5f);
          }
        }
        state_.rgb = desiredRgb_;
        state_.mode = ZhiyunLightState::Mode::Rgb;
      }
    }
    if (!valid && retryVerification()) return;
    if (valid && step_ < 2) {
      ++step_;
      verificationAttempts_ = 0;
      if (!sendRgbStep()) finishCommand(false, "RGB write failed");
      return;
    }
  } else if (operation_ == Operation::Refresh) {
    const uint8_t lastStep = supportsRgb(state_.model) ? 5 : 2;
    if (step_ == 0) {
      valid = parseBrightness(frame, state_.brightness, selector());
    } else if (step_ == 1) {
      valid = parseCct(frame, state_.kelvin, selector());
    } else if (step_ == 2) {
      valid = parsePower(frame, state_.on, selector());
    } else if (step_ == 3) {
      // Mode query (0x0006): update mode if payload carries selector + 80 00 + mode.
      valid = true;
      if (frame.payload != nullptr && frame.payloadLength >= 4 &&
          frame.payload[0] == selector() && frame.payload[1] == 0x80 &&
          frame.payload[2] == 0x00) {
        if (frame.payload[3] == 0x01) state_.mode = ZhiyunLightState::Mode::Rgb;
        else if (frame.payload[3] == 0x00) state_.mode = ZhiyunLightState::Mode::Cct;
      }
    } else if (step_ == 4) {
      float actual = 0.0f;
      valid = parseHue(frame, actual, selector(), false);
      if (valid) state_.hue = static_cast<uint16_t>(actual + 0.5f);
    } else {
      float actual = 0.0f;
      valid = parseSaturation(frame, actual, selector(), false);
      if (valid) {
        state_.saturation = static_cast<uint8_t>(actual + 0.5f);
        state_.rgb = hsvToRgb(state_.hue, state_.saturation);
      }
    }
    if (valid && step_ < lastStep) {
      ++step_;
      if (!sendVerificationStep()) finishCommand(false, "Refresh failed");
      return;
    }
  }
  if (valid && powerOnAfterLook_ &&
      (operation_ == Operation::Cct || operation_ == Operation::Rgb)) {
    // One transaction: the look is confirmed first, then the same command
    // powers the fixture on. A scene therefore never shows the previous look,
    // and the driver never hands off between two separately pending commands.
    powerOnAfterLook_ = false;
    if (beginPowerStage(true)) return;
    finishCommand(false, "Power write failed");
    return;
  }
  finishCommand(valid, valid ? nullptr : "State mismatch");
}

void ZhiyunLightClient::finishInitialization() {
  operation_ = Operation::None;
  quickSharedProbe_ = false;
  if (sharedTransport_) {
    // Give the shared gateway a short quiet interval before releasing the bus
    // to the next member or command.
    state_.phase = ZhiyunLightState::Phase::ReadingState;
    initializationReadyAtMs_ = millis() + 100;
    return;
  }
  markInitializationReady();
}

void ZhiyunLightClient::markInitializationReady() {
  state_.phase = ZhiyunLightState::Phase::Ready;
  state_.confirmed = true;
  state_.hasSavedDevice = true;
  state_.lastCommandFailed = false;
  state_.error[0] = '\0';
  haveTarget_ = true;
  pairingChanged_ = true;
  delete provisioningSnapshot_;
  provisioningSnapshot_ = nullptr;
  onboardingSelectionActive_ = false;
  markProtocolReady();
}

bool ZhiyunLightClient::beginPowerStage(bool on) {
  const uint16_t sequence = nextSequence();
  if (!writeFrame(buildPowerWrite(sequence, on, selector()))) return false;
  desiredPower_ = on;
  operation_ = Operation::Power;
  step_ = 0;
  verificationAttempts_ = 0;
  timeoutRetries_ = 0;
  state_.verificationField = 0;
  // The vendor gateway confirms power for every member the same way: it writes
  // the setter, then reads the member's own selector back. The two-fixture ZY
  // Vega capture showed the routed X60RGB member (selector 0) answering reads
  // on selector 0, never emitting a write-reply, so both models read back.
  verifyAtMs_ = millis() + verificationDelayMs();
  return true;
}

bool ZhiyunLightClient::executePower(bool on) {
  powerOnAfterLook_ = false;
  state_.requestedKelvin = 0;
  state_.readbackKelvin = 0;
  if (!beginPowerStage(on)) return false;
  state_.commandPending = true;
  state_.lastCommandFailed = false;
  return true;
}

bool ZhiyunLightClient::executeCct(uint16_t kelvin, uint8_t brightness,
                                   bool powerOnAfterLook) {
  const uint16_t normalizedKelvin = normalizeCct(kelvin);
  // The X100 can acknowledge two immediate writes while dropping the first
  // state change. Apply and confirm brightness before sending CCT.
  const uint16_t sequence = nextSequence();
  if (!writeFrame(buildBrightnessWrite(sequence, brightness, selector())))
    return false;
  desiredBrightness_ = brightness;
  desiredKelvin_ = normalizedKelvin;
  state_.requestedBrightness = brightness;
  state_.readbackBrightness = 0.0f;
  state_.requestedKelvin = normalizedKelvin;
  state_.readbackKelvin = 0;
  state_.verificationField = 1;
  operation_ = Operation::Cct;
  powerOnAfterLook_ = powerOnAfterLook;
  step_ = 0;
  verificationAttempts_ = 0;
  timeoutRetries_ = 0;
  previousBrightnessReadback_ = -1.0f;
  state_.commandPending = true;
  state_.lastCommandFailed = false;
  verifyAtMs_ = millis() + verificationDelayMs();
  return true;
}

bool ZhiyunLightClient::executeRgb(uint32_t rgb, uint8_t brightness,
                                   bool powerOnAfterLook) {
  desiredRgb_ = rgb;
  rgbToHsv(rgb, desiredHue_, desiredSaturation_);
  desiredBrightness_ = brightness;
  ZHIYUN_LIGHT_LOG.printf(
      "zhiyun_light event=rgb_request instance=%lu rgb=0x%06lx hue=%u "
      "saturation=%u brightness=%u\n",
      static_cast<unsigned long>(instanceId_),
      static_cast<unsigned long>(rgb), static_cast<unsigned>(desiredHue_),
      static_cast<unsigned>(desiredSaturation_),
      static_cast<unsigned>(brightness));
  state_.requestedBrightness = brightness;
  state_.readbackBrightness = 0.0f;
  state_.requestedHue = desiredHue_;
  state_.readbackHue = 0;
  state_.requestedSaturation = desiredSaturation_;
  state_.readbackSaturation = 0;
  state_.verificationField = 1;
  operation_ = Operation::Rgb;
  powerOnAfterLook_ = powerOnAfterLook;
  step_ = 0;
  verificationAttempts_ = 0;
  timeoutRetries_ = 0;
  previousBrightnessReadback_ = -1.0f;
  state_.commandPending = true;
  state_.lastCommandFailed = false;
  if (sendRgbStep()) return true;
  finishCommand(false, "RGB write failed");
  return false;
}

bool ZhiyunLightClient::executeRefresh() {
  operation_ = Operation::Refresh;
  step_ = 0;
  verificationAttempts_ = 0;
  timeoutRetries_ = 0;
  state_.commandPending = true;
  state_.lastCommandFailed = false;
  if (sendVerificationStep()) return true;
  finishCommand(false, "Refresh failed");
  return false;
}

bool ZhiyunLightClient::setPower(bool on) {
  if (!protocolReady() || state_.commandPending) return false;
  if (sharedTransport_) {
    pendingRequest_ = {};
    pendingRequest_.kind = PendingKind::Power;
    pendingRequest_.power = on;
    state_.commandPending = true;
    state_.lastCommandFailed = false;
    return true;
  }
  return executePower(on);
}

bool ZhiyunLightClient::setCct(uint16_t kelvin, uint8_t brightness,
                               bool powerOnAfterLook) {
  if (!protocolReady() || state_.commandPending || kelvin < kMinKelvin ||
      kelvin > kMaxKelvin || brightness > 100) return false;
  if (sharedTransport_) {
    pendingRequest_ = {};
    pendingRequest_.kind = PendingKind::Cct;
    pendingRequest_.kelvin = kelvin;
    pendingRequest_.brightness = brightness;
    pendingRequest_.powerOnAfterLook = powerOnAfterLook;
    state_.commandPending = true;
    state_.lastCommandFailed = false;
    return true;
  }
  return executeCct(kelvin, brightness, powerOnAfterLook);
}

bool ZhiyunLightClient::setRgb(uint32_t rgb, uint8_t brightness,
                               bool powerOnAfterLook) {
  if (!protocolReady() || state_.commandPending ||
      !supportsRgb(state_.model) || rgb > 0xffffff || brightness > 100)
    return false;
  if (sharedTransport_) {
    pendingRequest_ = {};
    pendingRequest_.kind = PendingKind::Rgb;
    pendingRequest_.rgb = rgb;
    pendingRequest_.brightness = brightness;
    pendingRequest_.powerOnAfterLook = powerOnAfterLook;
    state_.commandPending = true;
    state_.lastCommandFailed = false;
    return true;
  }
  return executeRgb(rgb, brightness, powerOnAfterLook);
}

bool ZhiyunLightClient::refresh() {
  if (!protocolReady() || state_.commandPending) return false;
  if (sharedTransport_) {
    pendingRequest_ = {};
    pendingRequest_.kind = PendingKind::Refresh;
    state_.commandPending = true;
    state_.lastCommandFailed = false;
    return true;
  }
  return executeRefresh();
}

bool ZhiyunLightClient::sendVerificationStep() {
  if (operation_ == Operation::Refresh && step_ == 3) {
    const uint8_t modePayload[] = {selector(), 0x80, 0x00, 0x00};
    return sendQuery(kCommandMode, modePayload, sizeof(modePayload));
  }
  uint16_t command = kCommandPower;
  if (operation_ == Operation::Rgb) {
    command = step_ == 0 ? kCommandHue
                         : (step_ == 1 ? kCommandSaturation
                                       : kCommandBrightness);
  } else if (operation_ == Operation::Cct) {
    command = step_ == 0 ? kCommandBrightness : kCommandCct;
  } else if (operation_ == Operation::Refresh) {
    if (step_ == 0) command = kCommandBrightness;
    else if (step_ == 1) command = kCommandCct;
    else if (step_ == 2) command = kCommandPower;
    else if (step_ == 4) command = kCommandHue;
    else command = kCommandSaturation;
  }
  return sendQuery(command);
}

bool ZhiyunLightClient::sendRgbStep() {
  if (operation_ != Operation::Rgb || step_ > 2) return false;
  const uint16_t sequence = nextSequence();
  FrameBytes frame;
  if (step_ == 0) {
    state_.verificationField = 3;
    frame = buildHueWrite(sequence, desiredHue_, selector());
  } else if (step_ == 1) {
    state_.verificationField = 4;
    frame = buildSaturationWrite(sequence, desiredSaturation_, selector());
  } else {
    state_.verificationField = 1;
    frame = buildBrightnessWrite(sequence, desiredBrightness_, selector());
  }
  ZHIYUN_LIGHT_LOG.printf(
      "zhiyun_light event=rgb_step instance=%lu step=%u hue=%u saturation=%u "
      "brightness=%g selector=%u\n",
      static_cast<unsigned long>(instanceId_), step_,
      static_cast<unsigned>(desiredHue_),
      static_cast<unsigned>(desiredSaturation_),
      static_cast<double>(desiredBrightness_), selector());
  if (!writeFrame(frame)) return false;
  // Hue, saturation and brightness setters are unacknowledged exactly like
  // power and CCT: the two-fixture vendor capture contains no setter reply for
  // any of them. Confirm each field with its own read-back before the next
  // write, so a dropped colour component cannot be reported as success.
  verifyAtMs_ = millis() + verificationDelayMs();
  return true;
}

bool ZhiyunLightClient::retryVerification(bool afterTimeout) {
  constexpr uint8_t kMaxRetries = 7;
  // A lost reply gets a few immediate re-reads, not the full mismatch budget:
  // the scene runner fails a step after CONFIG_SCENE_ACTION_TIMEOUT_MS, so the
  // recovery must stay well inside it. Three 900 ms attempts do.
  constexpr uint8_t kMaxTimeoutRetries = 3;
  if (operation_ == Operation::None || operation_ == Operation::Initialize)
    return false;
  if (afterTimeout) {
    if (timeoutRetries_ >= kMaxTimeoutRetries) return false;
    ++timeoutRetries_;
    verifyAtMs_ = millis();
    return true;
  }
  if (verificationAttempts_ >= kMaxRetries) return false;
  ++verificationAttempts_;
  verifyAtMs_ = millis() + verificationDelayMs();
  return true;
}

bool ZhiyunLightClient::noteBrightnessLimit(float actual) {
  const bool clamped = detectBrightnessLimit(
      desiredBrightness_, actual, previousBrightnessReadback_,
      state_.brightnessLimited, state_.maxBrightness);
  if (clamped) {
    state_.brightness = actual;
    ZHIYUN_LIGHT_LOG.printf(
        "zhiyun_light event=brightness_limit instance=%lu requested=%g "
        "delivered=%g\n",
        static_cast<unsigned long>(instanceId_),
        static_cast<double>(desiredBrightness_), static_cast<double>(actual));
  }
  return clamped;
}

void ZhiyunLightClient::finishCommand(bool success, const char* error) {
  powerOnAfterLook_ = false;
  awaitingResponse_ = false;
  verifyAtMs_ = 0;
  state_.commandPending = false;
  state_.lastCommandFailed = !success;
  verificationAttempts_ = 0;
  if (success) {
    state_.confirmed = true;
    state_.error[0] = '\0';
    state_.verificationField = 0;
  } else if (error != nullptr) {
    std::strncpy(state_.error, error, sizeof(state_.error) - 1);
    state_.error[sizeof(state_.error) - 1] = '\0';
  }
  operation_ = Operation::None;
}

void ZhiyunLightClient::startScan() {
  if (provisioningSnapshot_ != nullptr) {
    returnToOnboardingPicker();
  }
  begin();
  connectRequested_ = initialized_;
  haveTarget_ = false;
  state_.hasSavedDevice = false;
  if (linkHandle_ != studio::ble::kInvalidLinkHandle)
    studio::ble::bleCentral().disconnect(linkHandle_);
  beginScan();
}

void ZhiyunLightClient::forgetDevice() {
  haveTarget_ = false;
  targetAddress_[0] = '\0';
  targetName_[0] = '\0';
  state_.hasSavedDevice = false;
  state_.confirmed = false;
  pairingChanged_ = true;
  if (connectRequested_) startScan();
}

bool ZhiyunLightClient::cancelOnboarding() {
  discardProvisioningSnapshot();
  provisioner_.cancel();
  candidates_.clear();
  haveTarget_ = false;
  targetAddress_[0] = '\0';
  targetName_[0] = '\0';
  provisioningLink_ = false;
  pairingChanged_ = false;
  onboardingSelectionActive_ = false;
  connectRequested_ = false;
  if (!sharedTransport_ && linkHandle_ != studio::ble::kInvalidLinkHandle) {
    studio::ble::bleCentral().disconnect(linkHandle_, false);
  }
  return true;
}

bool ZhiyunLightClient::onboardingCandidate(
    size_t index, studio::OnboardingCandidate& candidate) const {
  const auto* entry = candidates_.at(index);
  if (entry == nullptr) return false;
  candidate = studio::OnboardingCandidate{};
  candidate.token = entry->token;
  candidate.addressType = entry->advertisement.address.type;
  candidate.rssi = entry->advertisement.rssi;
  std::strncpy(candidate.address, entry->advertisement.address.value,
               sizeof(candidate.address) - 1);
  studio::ble::advertisementName(entry->advertisement, candidate.name,
                                 sizeof(candidate.name));
  if (candidate.name[0] == '\0') {
    std::strncpy(candidate.name, "Zhiyun Light", sizeof(candidate.name) - 1);
  }
  return true;
}

bool ZhiyunLightClient::selectOnboardingCandidate(uint32_t token) {
  const auto* entry = candidates_.find(token);
  if (entry == nullptr || haveTarget_ || state_.hasSavedDevice) return false;
  if (!studio::ble::bleCentral().selectAdvertisement(linkHandle_,
                                                      entry->advertisement)) {
    state_.link = ZhiyunLightState::Link::Scanning;
    state_.phase = ZhiyunLightState::Phase::Idle;
    studio::ble::bleCentral().requestScan(linkHandle_, true);
    return false;
  }
  const MolusModel model = advertisementModel(entry->advertisement);
  state_.model = model;
  provisioningLink_ = matchesMolusAdvertisement(entry->advertisement, false);
  std::strncpy(targetAddress_, entry->advertisement.address.value,
               sizeof(targetAddress_) - 1);
  targetAddress_[sizeof(targetAddress_) - 1] = '\0';
  targetAddressType_ = entry->advertisement.address.type;
  studio::ble::advertisementName(entry->advertisement, targetName_,
                                 sizeof(targetName_));
  haveTarget_ = true;
  onboardingSelectionActive_ = true;
  state_.link = ZhiyunLightState::Link::Connecting;
  return true;
}

void ZhiyunLightClient::ignorePeerAddress(const char* address) {
  if (address == nullptr || address[0] == '\0') return;
  for (uint8_t i = 0; i < ignoredAddressCount_; ++i) {
    if (std::strcmp(ignoredAddresses_[i], address) == 0) return;
  }
  if (ignoredAddressCount_ >= CONFIG_BLE_MAX_SKIP_ADDRESSES) return;
  std::strncpy(ignoredAddresses_[ignoredAddressCount_], address,
               sizeof(ignoredAddresses_[0]) - 1);
  ignoredAddresses_[ignoredAddressCount_][sizeof(ignoredAddresses_[0]) - 1] =
      '\0';
  ++ignoredAddressCount_;
}

void ZhiyunLightClient::beginScan() {
  state_.link = ZhiyunLightState::Link::Scanning;
  state_.phase = ZhiyunLightState::Phase::Idle;
  studio::ble::bleCentral().requestScan(linkHandle_, true);
}

void ZhiyunLightClient::returnToOnboardingPicker(const char* error) {
  discardProvisioningSnapshot();
  provisioner_.cancel();
  candidates_.clear();
  haveTarget_ = false;
  targetAddress_[0] = '\0';
  targetName_[0] = '\0';
  provisioningLink_ = false;
  onboardingSelectionActive_ = false;
  routingSelector_ = 0;
  state_.model = MolusModel::Unknown;
  setupPending_ = false;
  provisioningDeadlineMs_ = 0;
  state_.link = ZhiyunLightState::Link::Scanning;
  state_.phase = ZhiyunLightState::Phase::Idle;
  if (error != nullptr) {
    std::strncpy(state_.error, error, sizeof(state_.error) - 1);
    state_.error[sizeof(state_.error) - 1] = '\0';
  }
  if (linkHandle_ != studio::ble::kInvalidLinkHandle) {
    studio::ble::bleCentral().disconnect(linkHandle_, false);
    studio::ble::bleCentral().requestScan(linkHandle_, true);
  }
}

void ZhiyunLightClient::discardProvisioningSnapshot() {
  // Provisioning Complete is irreversible from this controller: the fixture
  // has already committed the new keys. The newly persisted node must survive
  // later control-service failure, cancellation, or session teardown so a
  // retry can rediscover it instead of leaving an orphaned mesh member.
  delete provisioningSnapshot_;
  provisioningSnapshot_ = nullptr;
}

void ZhiyunLightClient::beginConnect() {
  studio::ble::Address address;
  std::strncpy(address.value, targetAddress_, sizeof(address.value) - 1);
  address.value[sizeof(address.value) - 1] = '\0';
  address.type = targetAddressType_;
  state_.link = ZhiyunLightState::Link::Connecting;
  studio::ble::bleCentral().requestConnect(linkHandle_, address);
}

void ZhiyunLightClient::handleDisconnect() {
  client_ = nullptr;
  writeCharacteristic_ = nullptr;
  notifyCharacteristic_ = nullptr;
  provisioningIn_ = nullptr;
  provisioningOut_ = nullptr;
  setupPending_ = false;
  awaitingResponse_ = false;
  verifyAtMs_ = 0;
  operation_ = Operation::None;
  scanner_.reset();
  provisioningLength_ = 0;
  provisioningDeadlineMs_ = 0;
  state_.link = ZhiyunLightState::Link::Disconnected;
  state_.phase = ZhiyunLightState::Phase::Idle;
  state_.commandPending = false;
  if (scanAfterProvision_ && connectRequested_) {
    scanAfterProvision_ = false;
    beginScan();
  }
}

bool ZhiyunLightClient::consumePairingUpdate(
    char* address, size_t addressCapacity, uint8_t& addressType, char* name,
    size_t nameCapacity, bool& paired) {
  if (!pairingChanged_) return false;
  pairingChanged_ = false;
  paired = haveTarget_;
  addressType = targetAddressType_;
  if (address != nullptr && addressCapacity > 0) {
    std::strncpy(address, targetAddress_, addressCapacity - 1);
    address[addressCapacity - 1] = '\0';
  }
  if (name != nullptr && nameCapacity > 0) {
    std::strncpy(name, targetName_, nameCapacity - 1);
    name[nameCapacity - 1] = '\0';
  }
  return true;
}

void ZhiyunLightClient::onBleAdvertisement(
    studio::ble::LinkHandle link,
    const studio::ble::Advertisement& advertisement) {
  if (link != linkHandle_) return;
  for (uint8_t i = 0; i < ignoredAddressCount_; ++i) {
    if (std::strcmp(ignoredAddresses_[i], advertisement.address.value) == 0)
      return;
  }
  const MolusModel advertisedModel = advertisementModel(advertisement);
  if (advertisedModel == MolusModel::Unknown ||
      (state_.model != MolusModel::Unknown &&
       state_.model != advertisedModel))
    return;
  const bool provisioned = matchesMolusAdvertisement(advertisement, true);
  const bool unprovisioned = matchesMolusAdvertisement(advertisement, false);
  if (!provisioned && !unprovisioned) return;
  if (onboardingSelectionActive_ && provisioningSnapshot_ != nullptr &&
      provisioned && !haveTarget_) {
    studio::ble::Address selectedAddress;
    std::strncpy(selectedAddress.value, targetAddress_,
                 sizeof(selectedAddress.value) - 1);
    selectedAddress.type = targetAddressType_;
    if (!matchesSelectedProvisionedAdvertisement(
            advertisement, selectedAddress,
            studio::mesh::repository().data().network.networkKey)) {
      return;
    }
    if (!studio::ble::bleCentral().selectAdvertisement(linkHandle_,
                                                        advertisement)) {
      returnToOnboardingPicker("Provisioned light unavailable");
      return;
    }
    std::strncpy(targetAddress_, advertisement.address.value,
                 sizeof(targetAddress_) - 1);
    targetAddress_[sizeof(targetAddress_) - 1] = '\0';
    targetAddressType_ = advertisement.address.type;
    studio::ble::advertisementName(advertisement, targetName_,
                                   sizeof(targetName_));
    haveTarget_ = true;
    state_.link = ZhiyunLightState::Link::Connecting;
  } else if (state_.hasSavedDevice && haveTarget_) {
    if (std::strcmp(targetAddress_, advertisement.address.value) == 0) {
      state_.link = ZhiyunLightState::Link::Connecting;
      studio::ble::bleCentral().selectAdvertisement(linkHandle_, advertisement);
    }
  } else if (!haveTarget_) {
    candidates_.observe(advertisement);
  }
}

void ZhiyunLightClient::onBleEvent(studio::ble::LinkHandle link,
                            const studio::ble::Event& event) {
  if (link != linkHandle_) return;
  if (event.type == studio::ble::EventType::Connected) {
    client_ = static_cast<NimBLEClient*>(
        studio::ble::bleCentral().nativeClient(linkHandle_));
    setupPending_ = true;
    setupAtMs_ = millis();
  } else if (event.type == studio::ble::EventType::ConnectFailed) {
    if (!state_.hasSavedDevice) returnToOnboardingPicker("Connect failed");
    else state_.link = ZhiyunLightState::Link::Disconnected;
  } else if (event.type == studio::ble::EventType::Disconnected) {
    if (onboardingSelectionActive_ && provisioningLink_ &&
        provisioningSnapshot_ == nullptr) {
      returnToOnboardingPicker("Provisioning disconnected");
    } else {
      handleDisconnect();
    }
  }
}

void ZhiyunLightClient::onNotifyBytes(const uint8_t* data, size_t length) {
  if (notifyStream_ == nullptr || data == nullptr || length == 0) return;
  xStreamBufferSend(static_cast<StreamBufferHandle_t>(notifyStream_), data,
                    length, 0);
}

void ZhiyunLightClient::drainNotifications() {
  if (notifyStream_ == nullptr) return;
  uint8_t bytes[128];
  size_t received = 0;
  while ((received = xStreamBufferReceive(
              static_cast<StreamBufferHandle_t>(notifyStream_), bytes,
              sizeof(bytes), 0)) > 0) {
    if (provisioningLink_)
      handleProvisioningBytes(bytes, received);
    else
      scanner_.feed(bytes, received,
                    [this](const ParsedFrame& frame) { handleFrame(frame); });
  }
}

}  // namespace zhiyun_light
