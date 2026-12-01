#pragma once

#include "core/device_manager.h"
#include "core/scene_registry.h"
#include "core/scene_step_executor.h"
#include "core/scene_target_lease.h"
#include "core/scene_validator.h"

namespace studio {

class SceneRunner {
 public:
  SceneRunner(DeviceManager& devices, SceneRegistry& registry);

  // Optional platform hook consulted while physical targets are still
  // preparing. Returning true means the network transport (Wi-Fi for Home
  // Assistant) may start now: the BLE runtime has already taken its large
  // contiguous initialization allocation and enough heap remains. Without a
  // hook, HA waits until every physical target is protocol-ready.
  using NetworkStartPolicy = bool (*)();
  void setEarlyNetworkPolicy(NetworkStartPolicy policy) {
    earlyNetworkPolicy_ = policy;
  }

  SceneValidationStatus validate(const SceneRecord& record) const;
  SceneValidationStatus validate(SceneId sceneId) const;

  // Connect and hold all Start/Stop targets; phase becomes Ready when linked.
  SceneRunStatus prepare(SceneId sceneId);
  // Reconcile an edited prepared scene using the normal transport ordering;
  // protocol-ready physical sessions remain eligible for retention.
  SceneRunStatus refreshPrepared(SceneId sceneId);
  SceneRunStatus start(SceneId sceneId);
  // Retry only unstarted/failed Start steps after a partial Start failure
  // without re-triggering already-started blind toggles.
  SceneRunStatus retryFailedStart();
  SceneRunStatus stop();
  void cancel();
  void tick(uint32_t nowMs);

  bool busy() const;
  bool holdsLinks() const;
  const SceneProgress& progress() const { return progress_; }

  // Compact RTC-noinit RAM execution journal (magic + FNV-1a CRC) preserving
  // mid-shoot armed state awareness across watchdog/brownout reboots.
  static bool readRecoveredJournal(SceneExecutionJournal& out);
  static void clearJournal();

 private:
  enum class Direction : uint8_t { None, Prepare, Start, Stop };

  using TargetSet = SceneTargetSet;

  static constexpr uint8_t kMaxWaveSteps =
      CONFIG_MAX_ACTIVE_INSTANCES < CONFIG_DEVICE_COMMAND_QUEUE_SIZE
          ? CONFIG_MAX_ACTIVE_INSTANCES
          : CONFIG_DEVICE_COMMAND_QUEUE_SIZE;

  struct WaveSlot {
    uint8_t stepIndex = 0;
    InstanceId targetId = kInvalidInstanceId;
    CommandType command = CommandType::Refresh;
    uint32_t requestId = 0;
    uint32_t startedMs = 0;
    uint32_t timeoutMs = CONFIG_SCENE_ACTION_TIMEOUT_MS;
    bool timeArmed = false;
    bool waitingForResult = false;
    bool waitingForConfirmation = false;
  };

  bool collectTargets(const SceneRecord& record, TargetSet& out) const;
  bool activateTargets(const TargetSet& targets);
  bool activateDeferredHomeAssistantTargets();
  void releaseTargets(const TargetSet& targets);
  void releaseTargetsExcept(const TargetSet& current,
                            const TargetSet& next);
  bool ownsTargets(const TargetSet& targets) const;
  bool allPhysicalTargetsConnected(const TargetSet& targets,
                                   InstanceId& waiting) const;
  bool allTargetsConnected(const TargetSet& targets, InstanceId& waiting) const;
  bool anyTargetRejected(const TargetSet& targets, InstanceId& rejected) const;
  void failRejectedTarget(InstanceId rejected);
  void setDetail(const char* text);
  void setDegraded(const char* text);
  void clearDegraded();
  void resetTrackingState();
  void resetWaveState();
  void cancelActiveWaveCommands();
  void fail(SceneRunStatus status, const char* detail);
  void finishStop(SceneRunStatus status);
  void beginStep(uint32_t nowMs, bool hasNowMs);
  void advanceStep(uint32_t nowMs);
  void dispatchWave(uint32_t nowMs, bool hasNowMs);
  void finishWave(uint32_t nowMs, bool hasNowMs);
  void onWaveStepSucceeded(const WaveSlot& slot);
  void onWaveStepFailed(const WaveSlot& slot, SceneRunStatus status,
                        const char* prefix);
  void recordStopFailure(SceneRunStatus status, InstanceId targetId,
                         const char* prefix);
  void updateHealthAndStatus();
  int targetIndex(InstanceId instanceId) const;
  uint32_t stepTimeoutMs(InstanceId targetId, CommandType command) const;
  bool shouldSkipStartStep(uint8_t startIndex) const;
  bool shouldSkipStopStep(uint8_t stopIndex) const;
  const SceneStep* stepAt(uint8_t index) const;
  const SceneStep* currentStep() const;
  uint8_t activeStepCount() const;

  DeviceManager& devices_;
  SceneRegistry& registry_;
  SceneValidator validator_;
  SceneStepExecutor executor_;
  SceneTargetLease targetLease_;
  SceneProgress progress_;
  SceneRecord activeScene_;
  TargetSet targets_;
  Direction direction_ = Direction::None;
  uint32_t phaseStartedMs_ = 0;
  bool phaseTimeArmed_ = false;
  uint32_t waitUntilMs_ = 0;
  bool waitArmed_ = false;
  bool armedTimeArmed_ = false;
  NetworkStartPolicy earlyNetworkPolicy_ = nullptr;
  uint32_t lastEarlyPolicyCheckMs_ = 0;
  bool earlyPolicyChecked_ = false;
  // Set when HA started before the physical targets were ready; HA then gets
  // its own CONFIG_SCENE_CONNECT_TIMEOUT_MS budget from this instant.
  uint32_t homeAssistantStartedMs_ = 0;
  uint32_t physicalReadyMs_ = 0;
  bool homeAssistantEarly_ = false;
  bool homeAssistantDeferred_ = false;
  bool homeAssistantPreparation_ = false;
  bool retryingFailedStart_ = false;

  WaveSlot waveSlots_[kMaxWaveSteps] = {};
  uint8_t waveCount_ = 0;
  uint8_t waveEndIndex_ = 0;
  uint32_t wavePendingMask_ = 0;
  bool waveHadFailure_ = false;
  SceneRunStatus waveFailureStatus_ = SceneRunStatus::Ok;
  char waveFailureDetail_[48] = "";

  SceneRunStatus firstStopFailureStatus_ = SceneRunStatus::Ok;
  char firstStopFailureDetail_[48] = "";

  bool targetExpectedRecording_[CONFIG_MAX_ACTIVE_INSTANCES] = {};
  bool targetSawConfirmedRecording_[CONFIG_MAX_ACTIVE_INSTANCES] = {};
  bool targetTriggeredUnconfirmed_[CONFIG_MAX_ACTIVE_INSTANCES] = {};
};

}  // namespace studio
