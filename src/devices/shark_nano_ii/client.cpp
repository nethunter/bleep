#include "devices/shark_nano_ii/client.h"

#include <Arduino.h>
#include <NimBLEDevice.h>

#include <cstring>
#include <string>

#include "core/ble/ble_runtime.h"
#include "core/ble/ble_timing.h"
#include "devices/shark_nano_ii/ble_match.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"

namespace shark {

namespace {

SharkClient* gNotifyClient = nullptr;

void notifyTrampoline(NimBLERemoteCharacteristic*, uint8_t* data, size_t length, bool) {
  if (gNotifyClient != nullptr) {
    gNotifyClient->onNotifyBytes(data, length);
  }
}

}  // namespace

bool SharkClient::begin() {
  if (initialized_) {
    return true;
  }
  if (notifyStream_ == nullptr) {
    notifyStream_ = xStreamBufferCreate(1024, 1);
  }
  if (notifyStream_ == nullptr) return false;
  studio::ble::ConnectPolicy policy;
  policy.connectTimeoutMs = 3000;
  policy.connectWatchdogMs = 3000;
  policy.diagnosticTag = "shark_nano_ii";
  linkHandle_ = studio::ble::bleCentral().acquire(*this, policy);
  initialized_ = linkHandle_ != studio::ble::kInvalidLinkHandle;
  if (!initialized_) {
    vStreamBufferDelete(static_cast<StreamBufferHandle_t>(notifyStream_));
    notifyStream_ = nullptr;
    return false;
  }
  gNotifyClient = this;
  return true;
}

bool SharkClient::activate(const char* address, uint8_t addressType,
                           const char* name, bool paired) {
  if (!begin()) return false;
  connectRequested_ = true;
  haveTarget_ = paired && address != nullptr && address[0] != '\0';
  targetAddr_[0] = '\0';
  targetName_[0] = '\0';
  targetAddrType_ = addressType;
  if (haveTarget_) {
    strncpy(targetAddr_, address, sizeof(targetAddr_) - 1);
    targetAddr_[sizeof(targetAddr_) - 1] = '\0';
  }
  if (name != nullptr) {
    strncpy(targetName_, name, sizeof(targetName_) - 1);
    targetName_[sizeof(targetName_) - 1] = '\0';
  }
  state_.hasSavedDevice = haveTarget_;
  strncpy(state_.deviceName, targetName_, sizeof(state_.deviceName) - 1);
  state_.deviceName[sizeof(state_.deviceName) - 1] = '\0';
  if (haveTarget_) {
    beginConnect();
  } else {
    beginScan();
  }
  return true;
}

void SharkClient::deactivate() {
  connectRequested_ = false;
  stopMotion();
  studio::ble::bleCentral().release(linkHandle_);
  linkHandle_ = studio::ble::kInvalidLinkHandle;
  initialized_ = false;
  client_ = nullptr;
  gNotifyClient = nullptr;
  if (notifyStream_ != nullptr) {
    vStreamBufferDelete(static_cast<StreamBufferHandle_t>(notifyStream_));
    notifyStream_ = nullptr;
  }
  setupPending_ = false;
  resetDeviceState();
  state_.link = Link::Disconnected;
}

void SharkClient::loop() {
  drainNotifications();

  if (!connectRequested_) {
    return;
  }

  if (setupPending_) {
    setupPending_ = false;
    if (client_ == nullptr || !client_->isConnected()) {
      studio::ble::bleCentral().markProtocolFailed(linkHandle_);
      return;
    }
    completeConnect();
  }

  const uint32_t now = millis();

  if (trackingPending_ && now > trackingPendingExpiryMs_) {
    trackingPending_ = false;
  }
}

void SharkClient::startScan() {
  // Manual (re)pairing: drop any current link and scan fresh.
  begin();
  connectRequested_ = true;
  teardownConnection();
  resetDeviceState();
  beginScan();
}

void SharkClient::forgetDevice() {
  haveTarget_ = false;
  targetAddr_[0] = '\0';
  targetName_[0] = '\0';
  state_.hasSavedDevice = false;
  pairingChanged_ = true;
  startScan();
}

bool SharkClient::consumePairingUpdate(char* address, size_t addressCapacity,
                                       uint8_t& addressType, char* name,
                                       size_t nameCapacity, bool& paired) {
  if (!pairingChanged_) {
    return false;
  }
  pairingChanged_ = false;
  paired = haveTarget_;
  addressType = targetAddrType_;
  if (address != nullptr && addressCapacity > 0) {
    strncpy(address, targetAddr_, addressCapacity - 1);
    address[addressCapacity - 1] = '\0';
  }
  if (name != nullptr && nameCapacity > 0) {
    strncpy(name, targetName_, nameCapacity - 1);
    name[nameCapacity - 1] = '\0';
  }
  return true;
}

void SharkClient::beginScan() {
  studio::ble::bleCentral().requestScan(linkHandle_, !haveTarget_);
  state_.link = Link::Scanning;
}

void SharkClient::beginConnect() {
  state_.link = Link::Connecting;
  studio::ble::Address address;
  std::strncpy(address.value, targetAddr_, sizeof(address.value) - 1);
  address.type = targetAddrType_;
  studio::ble::bleCentral().requestConnect(linkHandle_, address);
}

void SharkClient::completeConnect() {
  const uint32_t discoveryStartedMs = millis();
  NimBLERemoteService* service = client_->getService(NimBLEUUID("fff0"));
  if (service == nullptr) {
    state_.link = Link::Disconnected;
    studio::ble::bleCentral().markProtocolFailed(linkHandle_);
    studio::ble::logTiming(
        "shark_nano_ii", linkHandle_, "gatt_setup",
        millis() - discoveryStartedMs,
        millis() - studio::ble::bleCentral().timingStartedAt(linkHandle_),
        "failed");
    return;
  }

  writeChar_ = service->getCharacteristic(NimBLEUUID("fff2"));
  NimBLERemoteCharacteristic* notifyChar =
      service->getCharacteristic(NimBLEUUID("fff1"));
  if (writeChar_ == nullptr || notifyChar == nullptr) {
    writeChar_ = nullptr;
    state_.link = Link::Disconnected;
    studio::ble::bleCentral().markProtocolFailed(linkHandle_);
    return;
  }

  scanner_.reset();
  if (!notifyChar->subscribe(true, notifyTrampoline, true)) {
    writeChar_ = nullptr;
    state_.link = Link::Disconnected;
    studio::ble::bleCentral().markProtocolFailed(linkHandle_);
    studio::ble::logTiming(
        "shark_nano_ii", linkHandle_, "gatt_setup",
        millis() - discoveryStartedMs,
        millis() - studio::ble::bleCentral().timingStartedAt(linkHandle_),
        "failed");
    return;
  }

  resetDeviceState();
  strncpy(state_.deviceName, targetName_, sizeof(state_.deviceName) - 1);
  state_.deviceName[sizeof(state_.deviceName) - 1] = '\0';
  state_.link = Link::Connected;
  if (!sendHandshake()) {
    state_.link = Link::Disconnected;
    studio::ble::bleCentral().markProtocolFailed(linkHandle_);
    studio::ble::logTiming(
        "shark_nano_ii", linkHandle_, "gatt_setup",
        millis() - discoveryStartedMs,
        millis() - studio::ble::bleCentral().timingStartedAt(linkHandle_),
        "failed");
    return;
  }
  state_.hasSavedDevice = true;
  pairingChanged_ = true;
  studio::ble::bleCentral().markProtocolReady(linkHandle_);
  studio::ble::logTiming(
      "shark_nano_ii", linkHandle_, "gatt_setup",
      millis() - discoveryStartedMs,
      millis() - studio::ble::bleCentral().timingStartedAt(linkHandle_), "ok");
}

void SharkClient::teardownConnection() {
  studio::ble::bleCentral().disconnect(linkHandle_);
  writeChar_ = nullptr;
}

void SharkClient::handleDisconnect() {
  writeChar_ = nullptr;
  setupPending_ = false;
  resetDeviceState();
  state_.link = Link::Disconnected;
}

bool SharkClient::sendHandshake() {
  // Replay the connection handshake documented in protocol.md so the slider
  // begins pushing state, then request the initial snapshots.
  const uint8_t initData[1] = {0x02};
  return writeFrameRaw(encodeFrame(0x06, 0x18, initData, 1)) &&
         writeFrameRaw(buildControlPing(0x15, nextTx())) &&
         writeFrameRaw(buildControlPing(0x00, nextTx())) &&
         writeFrameRaw(buildControlPing(0x03, nextTx())) &&
         writeFrameRaw(buildTimingQuery(nextTx()));
}

bool SharkClient::refreshAll() {
  if (!connected()) {
    state_.lastCommandFailed = true;
    return false;
  }
  const bool ok = sendFrame(buildControlPing(0x00, nextTx())) &&
                  sendFrame(buildControlPing(0x03, nextTx())) &&
                  sendFrame(buildTimingQuery(nextTx()));
  state_.lastCommandFailed = !ok;
  return ok;
}

bool SharkClient::sendFrame(const FrameBytes& frame, bool response) {
  if (!connected()) {
    return false;
  }
  return writeFrameRaw(frame, response);
}

bool SharkClient::writeFrameRaw(const FrameBytes& frame, bool response) {
  if (writeChar_ == nullptr || frame.len == 0) {
    return false;
  }
  return writeChar_->writeValue(frame.bytes, frame.len, response);
}

void SharkClient::drainNotifications() {
  if (notifyStream_ == nullptr) {
    return;
  }
  StreamBufferHandle_t stream = static_cast<StreamBufferHandle_t>(notifyStream_);
  uint8_t buf[256];
  size_t got = 0;
  while ((got = xStreamBufferReceive(stream, buf, sizeof(buf), 0)) > 0) {
    scanner_.feed(buf, got, [this](const ParsedFrame& frame) { applyFrame(frame); });
  }
}

void SharkClient::applyFrame(const ParsedFrame& frame) {
  reduceFrame(state_, frame);

  if (frame.code == 0x08 && frame.dataLen == kTimingDataLen) {
    applyTimingTable(frame);
  }

  if (frame.family == 0x03 && frame.code == 0x02 && frame.kind == 0x0003 && frame.dataLen >= 3) {
    if (trackingPending_ && millis() <= trackingPendingExpiryMs_ &&
        frame.data[0] == trackingPendingTx_) {
      trackingPending_ = false;
      state_.tracking = trackingPendingValue_;
      state_.trackingKnown = true;
    }
  }
}

void SharkClient::applyTimingTable(const ParsedFrame& frame) {
  memcpy(timingTable_, frame.data, kTimingDataLen);
  haveTable_ = true;

  if (timingPending_ && timingPendingSlot_ > 0 && timingPendingSlot_ < kKeypointCount) {
    FrameBytes out;
    if (patchTimingTable(timingTable_, kTimingDataLen, timingPendingSlot_, timingPendingSpeed_,
                         timingPendingHold_, nextTx(), out)) {
      sendFrame(out);
    }
  }
  timingPending_ = false;
  timingPendingSlot_ = -1;
  timingPendingSpeed_ = -1;
  timingPendingHold_ = -1;
}

bool SharkClient::keypointSet(int slot) {
  if (!connected() || slot < 0 || slot >= kKeypointCount) {
    state_.lastCommandFailed = true;
    return false;
  }
  if (!sendFrame(buildKeypointAction(slot, kMarkerSet, nextTx()))) {
    state_.lastCommandFailed = true;
    return false;
  }
  sendFrame(buildControlPing(0x05, nextTx()));
  sendFrame(buildControlPing(0x03, nextTx()));
  state_.present[slot] = true;
  state_.presenceKnown = true;
  state_.stateOptimistic = true;
  state_.lastCommandFailed = false;
  return true;
}

bool SharkClient::keypointGo(int slot) {
  if (!connected() || slot < 0 || slot >= kKeypointCount || isMotionActive()) {
    state_.lastCommandFailed = true;
    return false;
  }
  const bool ok = sendFrame(buildKeypointAction(slot, kMarkerGo, nextTx()));
  state_.lastCommandFailed = !ok;
  if (ok) state_.stateOptimistic = true;
  return ok;
}

bool SharkClient::keypointDelete(int slot) {
  if (!connected() || slot < 0 || slot >= kKeypointCount) {
    state_.lastCommandFailed = true;
    return false;
  }
  if (!sendFrame(buildKeypointDelete(slot, state_.present, nextTx()))) {
    state_.lastCommandFailed = true;
    return false;
  }
  sendFrame(buildControlPing(0x05, nextTx()));
  sendFrame(buildControlPing(0x03, nextTx()));
  // Optimistic cascade: clears the target and any later configured slots.
  for (int i = slot; i < kKeypointCount; ++i) {
    if (i == slot || state_.present[i]) {
      state_.present[i] = false;
    }
  }
  state_.stateOptimistic = true;
  state_.lastCommandFailed = false;
  return true;
}

bool SharkClient::editTiming(int slot, int speed, int holdSeconds) {
  if (!connected() || slot <= 0 || slot >= kKeypointCount) {
    state_.lastCommandFailed = true;
    return false;  // A (slot 0) has no inbound travel segment.
  }
  if (haveTable_) {
    FrameBytes out;
    if (!patchTimingTable(timingTable_, kTimingDataLen, slot, speed, holdSeconds, nextTx(), out) ||
        !sendFrame(out)) {
      state_.lastCommandFailed = true;
      return false;
    }
    if (speed >= 0) {
      state_.speed[slot] = speed;
    }
    if (holdSeconds >= 0) {
      state_.hold[slot] = holdSeconds;
    }
    state_.stateOptimistic = true;
    state_.lastCommandFailed = false;
    return true;
  }

  // No table yet: stash the edit and request the table; applied on arrival.
  timingPending_ = true;
  timingPendingSlot_ = slot;
  if (speed >= 0) {
    timingPendingSpeed_ = speed;
  }
  if (holdSeconds >= 0) {
    timingPendingHold_ = holdSeconds;
  }
  return requestTiming();
}

bool SharkClient::setSpeed(int slot, int percent) {
  if (percent < 0) {
    percent = 0;
  } else if (percent > 100) {
    percent = 100;
  }
  return editTiming(slot, percent, -1);
}

bool SharkClient::setHold(int slot, int seconds) {
  if (seconds < 0) {
    seconds = 0;
  } else if (seconds > 255) {
    seconds = 255;
  }
  return editTiming(slot, -1, seconds);
}

bool SharkClient::requestTiming() {
  if (!connected()) {
    state_.lastCommandFailed = true;
    return false;
  }
  const bool ok = sendFrame(buildTimingQuery(nextTx()));
  state_.lastCommandFailed = !ok;
  return ok;
}

bool SharkClient::setRunState(uint8_t runState) {
  if (!connected()) {
    state_.lastCommandFailed = true;
    return false;
  }
  if (!sendFrame(buildRunState(runState, nextTx()))) {
    state_.lastCommandFailed = true;
    return false;
  }
  const char* text = "idle";
  if (runState == kRunStart) {
    text = "running";
  } else if (runState == kRunStandby) {
    text = "standby";
  } else if (runState == kRunStop) {
    text = "stopped";
  }
  state_.runStateCode = runState;
  // A fresh command clears any stale/frozen progress; live notifications
  // repopulate it once a new run actually starts moving.
  state_.runProgressKnown = false;
  state_.runPercent = 0.0f;
  state_.stateOptimistic = true;
  state_.lastCommandFailed = false;
  strncpy(state_.runText, text, sizeof(state_.runText) - 1);
  state_.runText[sizeof(state_.runText) - 1] = '\0';
  return true;
}

bool SharkClient::setLoop(bool on) {
  if (!connected()) {
    state_.lastCommandFailed = true;
    return false;
  }
  if (!sendFrame(buildLoop(on, nextTx()))) {
    state_.lastCommandFailed = true;
    return false;
  }
  state_.loopOn = on;
  state_.stateOptimistic = true;
  state_.lastCommandFailed = false;
  return true;
}

bool SharkClient::setDirection(bool reverse) {
  if (!connected()) {
    state_.lastCommandFailed = true;
    return false;
  }
  if (!sendFrame(buildDirection(reverse, nextTx()))) {
    state_.lastCommandFailed = true;
    return false;
  }
  state_.reverse = reverse;
  state_.stateOptimistic = true;
  state_.lastCommandFailed = false;
  return true;
}

bool SharkClient::setManualTracking(bool enabled) {
  if (!connected()) {
    state_.lastCommandFailed = true;
    return false;
  }
  const uint8_t tx = nextTx();
  if (!sendFrame(buildManualTracking(enabled, tx))) {
    state_.lastCommandFailed = true;
    return false;
  }
  trackingPending_ = true;
  trackingPendingTx_ = tx;
  trackingPendingValue_ = enabled;
  trackingPendingExpiryMs_ = millis() + 5000;
  state_.tracking = enabled;
  state_.trackingKnown = true;
  state_.stateOptimistic = true;
  state_.lastCommandFailed = false;
  return true;
}

bool SharkClient::setMotionVector(int slideVelocity, int panVelocity) {
  if (!connected()) {
    state_.lastCommandFailed = true;
    return false;
  }
  if (slideVelocity == 0 && panVelocity == 0) {
    return stopMotion();
  }
  // Use write-without-response for continuous joystick vectors so dragging
  // never stalls LVGL or the BLE loop.
  const bool ok = sendFrame(
      buildMotionVector(slideVelocity, panVelocity, nextTx()), false);
  if (ok) state_.manualMotionActive = true;
  state_.lastCommandFailed = !ok;
  return ok;
}

bool SharkClient::stopMotion() {
  if (!connected()) {
    state_.manualMotionActive = false;
    state_.lastCommandFailed = true;
    return false;
  }
  // Retry stopMotion() up to 3 times with ATT write-with-response so a dropped
  // packet never leaves the motor running.
  bool ok = false;
  for (uint8_t attempt = 0; attempt < 3; ++attempt) {
    if (sendFrame(buildMotionVector(0, 0, nextTx()), true)) {
      ok = true;
      break;
    }
  }
  if (ok) state_.manualMotionActive = false;
  state_.lastCommandFailed = !ok;
  return ok;
}

void SharkClient::onBleAdvertisement(
    studio::ble::LinkHandle link,
    const studio::ble::Advertisement& advertisement) {
  if (link != linkHandle_ || !matchesAdvertisement(advertisement)) {
    return;
  }
  // When a device is remembered, only auto-reconnect to that exact address so
  // we don't latch onto a different nearby slider. Pairing (no saved device)
  // accepts the first matching Shark Nano.
  if (haveTarget_ && targetAddr_[0] != '\0' &&
      std::strcmp(advertisement.address.value, targetAddr_) != 0) {
    return;
  }
  std::strncpy(targetAddr_, advertisement.address.value,
               sizeof(targetAddr_) - 1);
  targetAddrType_ = advertisement.address.type;
  if (!studio::ble::advertisementName(advertisement, targetName_,
                                      sizeof(targetName_))) {
    std::strncpy(targetName_, "Shark Nano II", sizeof(targetName_) - 1);
  }
  haveTarget_ = true;
  state_.link = Link::Connecting;
  studio::ble::bleCentral().selectAdvertisement(linkHandle_, advertisement);
}

void SharkClient::onBleEvent(studio::ble::LinkHandle link,
                             const studio::ble::Event& event) {
  if (link != linkHandle_) {
    return;
  }
  if (event.type == studio::ble::EventType::Connected) {
    client_ = static_cast<NimBLEClient*>(
        studio::ble::bleCentral().nativeClient(linkHandle_));
    if (client_ != nullptr) {
      setupPending_ = true;
    } else {
      studio::ble::bleCentral().markProtocolFailed(linkHandle_);
    }
  } else if (event.type == studio::ble::EventType::ConnectFailed) {
    state_.link = Link::Disconnected;
  } else if (event.type == studio::ble::EventType::Disconnected) {
    client_ = nullptr;
    handleDisconnect();
  }
}

bool SharkClient::protocolReady() const {
  return studio::ble::bleCentral().protocolReady(linkHandle_);
}

void SharkClient::onNotifyBytes(const uint8_t* data, size_t len) {
  if (notifyStream_ == nullptr || data == nullptr || len == 0) {
    return;
  }
  StreamBufferHandle_t stream = static_cast<StreamBufferHandle_t>(notifyStream_);
  xStreamBufferSend(stream, data, len, 0);
}

void SharkClient::resetDeviceState() {
  shark::resetDeviceState(state_);
  haveTable_ = false;
  timingPending_ = false;
  trackingPending_ = false;
}

}  // namespace shark
