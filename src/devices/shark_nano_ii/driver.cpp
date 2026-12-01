#include "devices/shark_nano_ii/driver.h"

#include <cstring>
#include <new>

namespace studio {

bool SharkDriver::activate(const DeviceRecord& record) {
  if (session_ != nullptr && session_->instanceId == record.instanceId) {
    return true;
  }
  if (session_ != nullptr) {
    return false;
  }
  session_ = new (std::nothrow) Session;
  if (session_ == nullptr) return false;
  session_->instanceId = record.instanceId;
  if (!session_->client.activate(
          record.bleAddress, record.bleAddressType,
          record.bleName[0] != '\0' ? record.bleName : record.displayName,
          record.paired)) {
    delete session_;
    session_ = nullptr;
    return false;
  }
  return true;
}

void SharkDriver::deactivate(InstanceId instanceId) {
  if (session_ != nullptr && session_->instanceId == instanceId) {
    session_->client.deactivate();
    delete session_;
    session_ = nullptr;
  }
}

void SharkDriver::loop() {
  if (session_ != nullptr) {
    session_->client.loop();
  }
}

CommandStatus SharkDriver::dispatch(const DeviceCommand& command) {
  if (session_ == nullptr || command.instanceId != session_->instanceId) {
    return CommandStatus::Unavailable;
  }

  switch (command.type) {
    case CommandType::Connect:
      session_->client.startScan();
      return CommandStatus::Succeeded;
    case CommandType::Disconnect:
      deactivate(command.instanceId);
      return CommandStatus::Succeeded;
    case CommandType::ForgetPairing:
      session_->client.forgetDevice();
      return CommandStatus::Succeeded;
    case CommandType::Refresh:
      return session_->client.refreshAll() ? CommandStatus::Succeeded
                                           : CommandStatus::Unavailable;
    case CommandType::KeypointSet:
      return session_->client.keypointSet(command.value0)
                 ? CommandStatus::Succeeded
                 : CommandStatus::Unavailable;
    case CommandType::KeypointGo:
      if (session_->client.isMotionActive()) return CommandStatus::Busy;
      return session_->client.keypointGo(command.value0)
                 ? CommandStatus::Succeeded
                 : CommandStatus::Unavailable;
    case CommandType::KeypointDelete:
      return session_->client.keypointDelete(command.value0)
                 ? CommandStatus::Succeeded
                 : CommandStatus::Unavailable;
    case CommandType::SetSpeed:
      return session_->client.setSpeed(command.value0, command.value1)
                 ? CommandStatus::Succeeded
                 : CommandStatus::Unavailable;
    case CommandType::SetHold:
      return session_->client.setHold(command.value0, command.value1)
                 ? CommandStatus::Succeeded
                 : CommandStatus::Unavailable;
    case CommandType::SetRunState:
      return session_->client.setRunState(static_cast<uint8_t>(command.value0))
                 ? CommandStatus::Succeeded
                 : CommandStatus::Unavailable;
    case CommandType::SetLoop:
      return session_->client.setLoop(command.value0 != 0)
                 ? CommandStatus::Succeeded
                 : CommandStatus::Unavailable;
    case CommandType::SetDirection:
      return session_->client.setDirection(command.value0 != 0)
                 ? CommandStatus::Succeeded
                 : CommandStatus::Unavailable;
    case CommandType::SetManualTracking:
      return session_->client.setManualTracking(command.value0 != 0)
                 ? CommandStatus::Succeeded
                 : CommandStatus::Unavailable;
    case CommandType::SetMotionVector:
      return session_->client.setMotionVector(command.value0, command.value1)
                 ? CommandStatus::Succeeded
                 : CommandStatus::Unavailable;
    case CommandType::StopMotion:
      return session_->client.stopMotion() ? CommandStatus::Succeeded
                                           : CommandStatus::Unavailable;
  }
  return CommandStatus::Unsupported;
}

DeviceRuntimeState SharkDriver::runtimeState(InstanceId instanceId) const {
  DeviceRuntimeState state;
  if (session_ == nullptr || instanceId != session_->instanceId) {
    return state;
  }
  const shark::SharkClient::State& clientState = session_->client.state();
  switch (clientState.link) {
    case shark::SharkClient::Link::Disconnected:
      state.link = LinkState::Disconnected;
      break;
    case shark::SharkClient::Link::Scanning:
      state.link = LinkState::Scanning;
      break;
    case shark::SharkClient::Link::Connecting:
      state.link = LinkState::Connecting;
      break;
    case shark::SharkClient::Link::Connected:
      state.link = LinkState::Connected;
      break;
  }
  state.protocolReady = session_->client.protocolReady();
  state.commandFailed = clientState.lastCommandFailed;
  state.motionActive = isMotionActive(instanceId);
  if (state.link != LinkState::Connected) {
    state.quality = StateQuality::Unknown;
  } else if (clientState.stateOptimistic) {
    state.quality = StateQuality::Optimistic;
  } else if (clientState.stateConfirmed) {
    state.quality = StateQuality::Confirmed;
  } else {
    state.quality = StateQuality::Unknown;
  }
  return state;
}

bool SharkDriver::isMotionActive(InstanceId instanceId) const {
  return session_ != nullptr && instanceId == session_->instanceId &&
         session_->client.isMotionActive();
}

const void* SharkDriver::specializedState(InstanceId instanceId) const {
  return session_ != nullptr && instanceId == session_->instanceId
             ? &session_->client.state()
             : nullptr;
}

bool SharkDriver::cancelOnboarding(const DeviceRecord& record) {
  if (session_ != nullptr && session_->instanceId == record.instanceId) {
    session_->client.forgetDevice();
  }
  return true;
}

bool SharkDriver::consumePairingUpdate(InstanceId instanceId,
                                       DeviceRecord& record) {
  char address[kBleAddressCapacity] = "";
  char name[kBleNameCapacity] = "";
  uint8_t addressType = 0;
  bool paired = false;
  if (session_ == nullptr || instanceId != session_->instanceId ||
      !session_->client.consumePairingUpdate(address, sizeof(address), addressType,
                                            name, sizeof(name), paired)) {
    return false;
  }
  record.paired = paired;
  record.bleAddressType = addressType;
  std::strncpy(record.bleAddress, address, sizeof(record.bleAddress) - 1);
  std::strncpy(record.bleName, name, sizeof(record.bleName) - 1);
  return true;
}

}  // namespace studio
