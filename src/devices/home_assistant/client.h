#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "core/device_types.h"
#include "core/home_assistant_config.h"
#include "devices/home_assistant/protocol.h"

namespace home_assistant {

struct EntityState {
  bool present = false;
  bool available = false;
  bool stateKnown = false;
  bool on = false;
  bool commandPending = false;
  bool commandAttempted = false;
  bool authFailed = false;
  studio::CommandStatus lastCommand = studio::CommandStatus::Unavailable;
  char stateText[20] = "unknown";
};

struct RestWorkerContext;

class HomeAssistantClient {
 public:
  static constexpr size_t kMaxEntities = 4;

  ~HomeAssistantClient();

  bool activate(const studio::DeviceRecord& record);
  void deactivate(studio::InstanceId instanceId);
  void loop();
  studio::CommandStatus dispatch(const studio::DeviceCommand& command);
  studio::DeviceRuntimeState runtimeState(studio::InstanceId instanceId) const;
  const EntityState* entityState(studio::InstanceId instanceId) const;
  void enqueueFrame(const uint8_t* payload, size_t length);
  void markWebsocketDisconnected();
  // Completes a deferred station shutdown. Runs from the driver loop even
  // when no client instance exists, because the last deactivation deletes
  // the client while the radio still needs its settle time.
  static void pumpShutdown(uint32_t nowMs);

 private:
  struct Session {
    studio::InstanceId instanceId = studio::kInvalidInstanceId;
    studio::HomeAssistantDomain domain = studio::HomeAssistantDomain::None;
    char entityId[studio::kHomeAssistantEntityIdCapacity] = "";
    EntityState state;
    uint32_t pendingMessageId = 0;
    bool expectedOn = false;
    bool commandIdempotent = false;
    uint32_t pendingSince = 0;
    bool refreshNeeded = false;
    uint32_t refreshAfterMs = 0;
    uint8_t refreshFailures = 0;
  };

  Session* sessionFor(studio::InstanceId instanceId);
  const Session* sessionFor(studio::InstanceId instanceId) const;
  bool acquireWifi();
  void releaseWifi();
  bool connectRuntime();
  void disconnectRuntime();
  void processMessage(const ParsedWsMessage& message);
  void rebuildSubscription();
  void refreshInitialStates();
  void startRestRefresh(Session& session);
  void pollRestResult();
  void stopRestWorker();
  void applyState(Session& session, const char* state);
  void setFailure(studio::CommandStatus status);
  void setAuthInvalid();

  Session sessions_[kMaxEntities] = {};
  size_t sessionCount_ = 0;
  bool wifiStarted_ = false;
  bool websocketStarted_ = false;
  bool authenticated_ = false;
  bool subscribed_ = false;
  bool subscriptionDirty_ = false;
  bool authInvalid_ = false;
  uint32_t subscriptionId_ = 0;
  uint32_t nextMessageId_ = 10;
  uint32_t wifiDisconnectedAt_ = 0;
  uint32_t wifiStartedAtMs_ = 0;
  bool fastJoinAttempt_ = false;
  bool wifiAssociated_ = false;
  uint32_t retryAt_ = 0;
  uint8_t failures_ = 0;
  studio::HomeAssistantConfig config_;
  static constexpr size_t kMessageQueueCapacity = 8;
  ParsedWsMessage messages_[kMessageQueueCapacity] = {};
  uint8_t messageHead_ = 0;
  uint8_t messageTail_ = 0;
  std::atomic<uint8_t> messageCount_{0};
  uint32_t droppedFrames_ = 0;
  bool websocketDisconnected_ = false;
  RestWorkerContext* restWorker_ = nullptr;
  uint32_t restGeneration_ = 1;
  bool restInFlight_ = false;
  studio::InstanceId restInFlightInstance_ = studio::kInvalidInstanceId;
  bool restConfirmingCommand_ = false;
};

}  // namespace home_assistant
