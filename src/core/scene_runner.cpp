#include "core/scene_runner.h"

#include <cstddef>
#include <cstdio>
#include <cstring>

#if defined(ARDUINO)
#include <Arduino.h>
#endif

#if defined(ARDUINO_ARCH_ESP32) || defined(ESP_PLATFORM)
#include <esp_attr.h>
#define BLEEP_RTC_NOINIT RTC_NOINIT_ATTR
#else
#define BLEEP_RTC_NOINIT
#endif

#include "core/ble/ble_timing.h"
#include "core/blob_codec.h"
#include "core/command_traits.h"

namespace studio {
namespace {

constexpr uint32_t kEarlyNetworkPolicyIntervalMs = 250;
constexpr uint32_t kRtcJournalMagic = 0x53434A31u;  // "SCJ1"

struct RtcJournalSlot {
  uint32_t magic;
  uint32_t sceneId;
  uint32_t startedStepMask;
  uint8_t armed;
  uint8_t reserved[3];
  uint32_t checksum;
};

BLEEP_RTC_NOINIT RtcJournalSlot gRtcExecutionJournal;

uint32_t computeJournalChecksum(const RtcJournalSlot& slot) {
  return fnv1a(reinterpret_cast<const uint8_t*>(&slot),
               offsetof(RtcJournalSlot, checksum));
}

void writeRtcJournal(SceneId sceneId, bool armed,
                     SceneStepMask startedStepMask) {
  RtcJournalSlot next = {};
  next.magic = kRtcJournalMagic;
  next.sceneId = sceneId;
  next.startedStepMask = startedStepMask;
  next.armed = armed ? 1 : 0;
  next.checksum = computeJournalChecksum(next);
  gRtcExecutionJournal = next;
}

template <size_t N>
void copyText(char (&destination)[N], const char* text) {
  if (text == nullptr) {
    destination[0] = '\0';
    return;
  }
  std::strncpy(destination, text, N - 1);
  destination[N - 1] = '\0';
}

int8_t correspondingStartStepIndex(const SceneRecord& record,
                                   uint8_t stopIndex) {
  if (record.stopMode != SceneStopMode::Generated) {
    return -1;
  }
  uint8_t generatedIndex = 0;
  for (uint8_t i = record.startCount; i > 0; --i) {
    SceneStep generated;
    if (!makeGeneratedStopStep(record.startSteps[i - 1], generated)) {
      continue;
    }
    if (generatedIndex == stopIndex) {
      return static_cast<int8_t>(i - 1);
    }
    ++generatedIndex;
  }
  return -1;
}

const char* validationDetail(SceneValidationStatus status) {
  switch (status) {
    case SceneValidationStatus::Empty: return "Add steps";
    case SceneValidationStatus::TooManyBleLinks: return "Max 4 BLE links";
    case SceneValidationStatus::TooManyTargets: return "Too many targets";
    case SceneValidationStatus::DisabledTarget: return "Target disabled";
    default: return "Invalid sequence";
  }
}

void logSceneDefinition(const char* event, const SceneRecord& record) {
#if defined(ARDUINO)
#if ARDUINO_USB_CDC_ON_BOOT
  Print& output = Serial0;
#else
  Print& output = Serial;
#endif
  output.printf("scene event=%s scene=%lu name=%s start_count=%u stop_count=%u\n",
                event, static_cast<unsigned long>(record.sceneId), record.name,
                static_cast<unsigned>(record.startCount),
                static_cast<unsigned>(record.stopCount));
  for (uint8_t i = 0; i < record.startCount; ++i) {
    const SceneStep& step = record.startSteps[i];
    output.printf(
        "scene event=start_step scene=%lu step=%u type=%u target=%lu "
        "command=%u wait_ms=%lu value0=%ld value1=%ld value2=%ld\n",
        static_cast<unsigned long>(record.sceneId),
        static_cast<unsigned>(i + 1), static_cast<unsigned>(step.type),
        static_cast<unsigned long>(step.targetId),
        static_cast<unsigned>(step.command),
        static_cast<unsigned long>(step.waitMs), static_cast<long>(step.value0),
        static_cast<long>(step.value1), static_cast<long>(step.value2));
  }
#else
  (void)event;
  (void)record;
#endif
}

void logSceneAction(const char* event, SceneId sceneId, uint8_t stepIndex,
                    const SceneStep* step, int status,
                    const DeviceRuntimeState* runtime = nullptr) {
#if defined(ARDUINO)
#if ARDUINO_USB_CDC_ON_BOOT
  Print& output = Serial0;
#else
  Print& output = Serial;
#endif
  output.printf(
      "scene event=%s scene=%lu step=%u target=%lu command=%u status=%d "
      "link=%u ready=%u pending=%u failed=%u\n",
      event, static_cast<unsigned long>(sceneId),
      static_cast<unsigned>(stepIndex + 1),
      static_cast<unsigned long>(step != nullptr ? step->targetId
                                                 : kInvalidInstanceId),
      static_cast<unsigned>(step != nullptr ? step->command
                                            : CommandType::Refresh),
      status,
      static_cast<unsigned>(runtime != nullptr ? runtime->link
                                               : LinkState::Disconnected),
      runtime != nullptr && runtime->protocolReady ? 1u : 0u,
      runtime != nullptr && runtime->commandPending ? 1u : 0u,
      runtime != nullptr && runtime->commandFailed ? 1u : 0u);
#else
  (void)event;
  (void)sceneId;
  (void)stepIndex;
  (void)step;
  (void)status;
  (void)runtime;
#endif
}

}  // namespace

SceneRunner::SceneRunner(DeviceManager& devices, SceneRegistry& registry)
    : devices_(devices),
      registry_(registry),
      validator_(devices),
      executor_(devices),
      targetLease_(devices) {}

bool SceneRunner::readRecoveredJournal(SceneExecutionJournal& out) {
  out = {};
  const RtcJournalSlot slot = gRtcExecutionJournal;
  if (slot.magic != kRtcJournalMagic || slot.armed > 1 ||
      slot.checksum != computeJournalChecksum(slot)) {
    return false;
  }
  if (slot.armed == 0 || slot.sceneId == kInvalidSceneId) {
    return false;
  }
  out.sceneId = slot.sceneId;
  out.armed = true;
  out.startedStepMask = slot.startedStepMask;
  return true;
}

void SceneRunner::clearJournal() {
  writeRtcJournal(kInvalidSceneId, false, 0);
}

SceneValidationStatus SceneRunner::validate(const SceneRecord& record) const {
  return validator_.validate(record);
}

SceneValidationStatus SceneRunner::validate(SceneId sceneId) const {
  const SceneRecord* record = registry_.find(sceneId);
  if (record == nullptr) {
    return SceneValidationStatus::MissingTarget;
  }
  return validate(*record);
}

bool SceneRunner::collectTargets(const SceneRecord& record, TargetSet& out) const {
  return targetLease_.collect(record, out);
}

bool SceneRunner::activateTargets(const TargetSet& targets) {
  homeAssistantDeferred_ = false;
  homeAssistantPreparation_ = false;
  homeAssistantEarly_ = false;
  homeAssistantStartedMs_ = 0;
  physicalReadyMs_ = 0;
  lastEarlyPolicyCheckMs_ = 0;
  earlyPolicyChecked_ = false;

  bool hasPhysicalTarget = false;
  bool hasColdHomeAssistantTarget = false;
  for (uint8_t i = 0; i < targets.count; ++i) {
    const DeviceRecord* record = devices_.find(targets.ids[i]);
    if (record != nullptr && record->driverId == DriverId::HomeAssistant) {
      if (!devices_.isActive(targets.ids[i])) {
        hasColdHomeAssistantTarget = true;
      }
    } else {
      hasPhysicalTarget = true;
    }
  }
  homeAssistantPreparation_ = hasColdHomeAssistantTarget && !hasPhysicalTarget;

  InstanceId acquiredIds[CONFIG_MAX_ACTIVE_INSTANCES] = {};
  uint8_t acquiredCount = 0;

  // Immediately re-own any already-active retained HA targets BEFORE acquiring
  // physical targets so Pass 0 cannot evict this scene's own retained HA slots.
  for (uint8_t i = 0; i < targets.count; ++i) {
    const DeviceRecord* record = devices_.find(targets.ids[i]);
    if (record == nullptr || record->driverId != DriverId::HomeAssistant ||
        !devices_.isActive(targets.ids[i])) {
      continue;
    }
    if (!devices_.acquire(targets.ids[i], ConnectionOwner::Sequence)) {
      for (uint8_t acquired = 0; acquired < acquiredCount; ++acquired) {
        devices_.release(acquiredIds[acquired], ConnectionOwner::Sequence);
      }
      return false;
    }
    acquiredIds[acquiredCount++] = targets.ids[i];
  }

  // BLE setup needs both a large contiguous initialization allocation and
  // enough headroom for blocking GATT discovery. Bring physical transports to
  // protocol readiness before cold HA starts Wi-Fi, regardless of authored order.
  for (uint8_t pass = 0; pass < 2; ++pass) {
    const bool homeAssistantPass = pass == 1;
    if (homeAssistantPass && hasPhysicalTarget && hasColdHomeAssistantTarget) {
      homeAssistantDeferred_ = true;
      break;
    }
    // Physical pass: recorders and lights first, cameras last. A recorder
    // establishes in under a second when awake, while a sleeping camera can
    // hold the single controller connect procedure through several failed
    // pokes; acquisition order sets the initial connect queue order.
    InstanceId ordered[CONFIG_MAX_ACTIVE_INSTANCES] = {};
    uint8_t orderedCount = 0;
    for (uint8_t rank = 0; rank < 3 && !homeAssistantPass; ++rank) {
      for (uint8_t i = 0; i < targets.count; ++i) {
        const DeviceRecord* record = devices_.find(targets.ids[i]);
        if (record == nullptr || record->driverId == DriverId::HomeAssistant) {
          continue;
        }
        const DeviceType type = devices_.profile(targets.ids[i]).type;
        const uint8_t targetRank = type == DeviceType::Recorder ? 0
                                   : type == DeviceType::Camera  ? 2
                                                                 : 1;
        if (targetRank == rank) ordered[orderedCount++] = targets.ids[i];
      }
    }
    if (homeAssistantPass) {
      for (uint8_t i = 0; i < targets.count; ++i) {
        const DeviceRecord* record = devices_.find(targets.ids[i]);
        if (record != nullptr && record->driverId == DriverId::HomeAssistant &&
            !devices_.ownedBy(targets.ids[i], ConnectionOwner::Sequence)) {
          ordered[orderedCount++] = targets.ids[i];
        }
      }
    }
    for (uint8_t i = 0; i < orderedCount; ++i) {
      const DeviceRecord* record = devices_.find(ordered[i]);
      const bool homeAssistant =
          record != nullptr && record->driverId == DriverId::HomeAssistant;
      if (homeAssistant != homeAssistantPass) {
        continue;
      }
      const bool acquired =
          devices_.acquire(ordered[i], ConnectionOwner::Sequence);
      const SceneStep diagnosticStep =
          makeActionStep(ordered[i], CommandType::Connect);
      const DeviceRuntimeState runtime = devices_.runtimeState(ordered[i]);
      logSceneAction("acquire_target", progress_.sceneId, i, &diagnosticStep,
                     acquired ? 0 : 1, &runtime);
      if (!acquired) {
        for (uint8_t acquired = 0; acquired < acquiredCount; ++acquired) {
          devices_.release(acquiredIds[acquired], ConnectionOwner::Sequence);
        }
        return false;
      }
      acquiredIds[acquiredCount++] = ordered[i];
    }
  }
  return true;
}

bool SceneRunner::activateDeferredHomeAssistantTargets() {
  InstanceId acquiredIds[CONFIG_MAX_ACTIVE_INSTANCES] = {};
  uint8_t acquiredCount = 0;
  for (uint8_t i = 0; i < targets_.count; ++i) {
    const DeviceRecord* record = devices_.find(targets_.ids[i]);
    if (record == nullptr || record->driverId != DriverId::HomeAssistant) {
      continue;
    }
    if (devices_.ownedBy(targets_.ids[i], ConnectionOwner::Sequence)) {
      continue;
    }
    if (!devices_.acquire(targets_.ids[i], ConnectionOwner::Sequence)) {
      for (uint8_t acquired = 0; acquired < acquiredCount; ++acquired) {
        devices_.release(acquiredIds[acquired], ConnectionOwner::Sequence);
      }
      return false;
    }
    acquiredIds[acquiredCount++] = targets_.ids[i];
  }
  homeAssistantPreparation_ = true;
  return true;
}

void SceneRunner::releaseTargets(const TargetSet& targets) {
  targetLease_.release(targets);
}

void SceneRunner::releaseTargetsExcept(const TargetSet& current,
                                       const TargetSet& next) {
  targetLease_.releaseExcept(current, next);
}

bool SceneRunner::ownsTargets(const TargetSet& targets) const {
  return targetLease_.owns(targets);
}

bool SceneRunner::allTargetsConnected(const TargetSet& targets,
                                      InstanceId& waiting) const {
  waiting = kInvalidInstanceId;
  for (uint8_t i = 0; i < targets.count; ++i) {
    const DeviceRuntimeState runtime = devices_.runtimeState(targets.ids[i]);
    if (runtime.link != LinkState::Connected || !runtime.protocolReady) {
      waiting = targets.ids[i];
      return false;
    }
  }
  return true;
}

bool SceneRunner::allPhysicalTargetsConnected(const TargetSet& targets,
                                              InstanceId& waiting) const {
  waiting = kInvalidInstanceId;
  for (uint8_t i = 0; i < targets.count; ++i) {
    const DeviceRecord* record = devices_.find(targets.ids[i]);
    if (record != nullptr && record->driverId == DriverId::HomeAssistant) {
      continue;
    }
    const DeviceRuntimeState runtime = devices_.runtimeState(targets.ids[i]);
    if (runtime.link != LinkState::Connected || !runtime.protocolReady) {
      waiting = targets.ids[i];
      return false;
    }
  }
  return true;
}

bool SceneRunner::anyTargetRejected(const TargetSet& targets,
                                    InstanceId& rejected) const {
  rejected = kInvalidInstanceId;
  for (uint8_t i = 0; i < targets.count; ++i) {
    if (devices_.runtimeState(targets.ids[i]).pairingRejected) {
      rejected = targets.ids[i];
      return true;
    }
  }
  return false;
}

void SceneRunner::failRejectedTarget(InstanceId rejected) {
  // The peer keeps accepting and dropping the link, so waiting out the
  // connect budget cannot help. Name the device that needs a new pairing.
  const DeviceRuntimeState runtime = devices_.runtimeState(rejected);
  logSceneAction("pairing_rejected", progress_.sceneId, 0, nullptr,
                 static_cast<int>(rejected), &runtime);
  const DeviceRecord* record = devices_.find(rejected);
  char detail[48];
  std::snprintf(detail, sizeof(detail), "Re-pair %s",
                record != nullptr ? record->displayName : "?");
  progress_.connectTarget = rejected;
  fail(SceneRunStatus::ActionFailed, detail);
}

void SceneRunner::setDetail(const char* text) {
  copyText(progress_.detail, text);
}

void SceneRunner::setDegraded(const char* text) {
  progress_.degraded = true;
  copyText(progress_.degradedDetail, text);
  copyText(progress_.detail, text);
}

void SceneRunner::clearDegraded() {
  progress_.degraded = false;
  progress_.degradedDetail[0] = '\0';
}

void SceneRunner::resetTrackingState() {
  for (uint8_t i = 0; i < CONFIG_MAX_ACTIVE_INSTANCES; ++i) {
    targetExpectedRecording_[i] = false;
    targetSawConfirmedRecording_[i] = false;
    targetTriggeredUnconfirmed_[i] = false;
  }
  firstStopFailureStatus_ = SceneRunStatus::Ok;
  firstStopFailureDetail_[0] = '\0';
  retryingFailedStart_ = false;
  armedTimeArmed_ = false;
}

void SceneRunner::resetWaveState() {
  for (uint8_t i = 0; i < kMaxWaveSteps; ++i) {
    waveSlots_[i] = WaveSlot{};
  }
  waveCount_ = 0;
  waveEndIndex_ = 0;
  wavePendingMask_ = 0;
  waveHadFailure_ = false;
  waveFailureStatus_ = SceneRunStatus::Ok;
  waveFailureDetail_[0] = '\0';
  waitArmed_ = false;
  waitUntilMs_ = 0;
}

void SceneRunner::cancelActiveWaveCommands() {
  for (uint8_t w = 0; w < waveCount_; ++w) {
    if ((wavePendingMask_ & (1u << w)) != 0 && waveSlots_[w].requestId != 0) {
      executor_.cancel(waveSlots_[w].requestId, waveSlots_[w].targetId);
    }
  }
  resetWaveState();
}

void SceneRunner::fail(SceneRunStatus status, const char* detail) {
  const SceneStep* step = currentStep();
  const DeviceRuntimeState runtime =
      step != nullptr ? devices_.runtimeState(step->targetId)
                      : DeviceRuntimeState{};
  logSceneAction("failed", progress_.sceneId, progress_.stepIndex, step,
                 static_cast<int>(status), &runtime);
  cancelActiveWaveCommands();
  progress_.lastStatus = status;
  progress_.phase = ScenePhase::Failed;
  progress_.runningStart = false;
  progress_.stepResult = SceneStepResult::Failed;
  setDetail(detail);
  direction_ = Direction::None;
  retryingFailedStart_ = false;
  phaseTimeArmed_ = false;
  // Sequence ownership stays in place so Stop or retryFailedStart() can still
  // run after a partial Start failure.
}

void SceneRunner::finishStop(SceneRunStatus status) {
  resetWaveState();
  progress_.lastStatus = status;
  progress_.runningStart = false;
  direction_ = Direction::None;
  retryingFailedStart_ = false;
  phaseTimeArmed_ = false;
  if (status == SceneRunStatus::Ok && !progress_.anyStopFailed) {
    progress_.phase = ScenePhase::Completed;
    progress_.stepResult = SceneStepResult::Succeeded;
    progress_.startedStepMask = 0;
    progress_.failedStartStepMask = 0;
    progress_.failedStopStepMask = 0;
    progress_.armedSinceMs = 0;
    progress_.confirmedRecordingCount = 0;
    progress_.unconfirmedTriggerCount = 0;
    progress_.droppedCount = 0;
    progress_.anyStopFailed = false;
    clearDegraded();
    resetTrackingState();
    setDetail("Stopped");
    clearJournal();
  } else {
    progress_.phase = ScenePhase::Failed;
    progress_.stepResult = SceneStepResult::Failed;
    setDetail(firstStopFailureDetail_[0] != '\0' ? firstStopFailureDetail_
                                                 : "Stop failed");
    if (progress_.startedStepMask != 0) {
      writeRtcJournal(progress_.sceneId, true, progress_.startedStepMask);
    } else {
      clearJournal();
    }
  }
}

bool SceneRunner::busy() const {
  return progress_.phase == ScenePhase::Connecting ||
         progress_.phase == ScenePhase::RunningStart ||
         progress_.phase == ScenePhase::RunningStop;
}

bool SceneRunner::holdsLinks() const {
  return ownsTargets(targets_) || progress_.phase == ScenePhase::Ready ||
         progress_.phase == ScenePhase::IdleArmed ||
         progress_.phase == ScenePhase::Connecting ||
         progress_.phase == ScenePhase::RunningStart ||
         progress_.phase == ScenePhase::RunningStop ||
         (progress_.phase == ScenePhase::Failed && targets_.count > 0);
}

int SceneRunner::targetIndex(InstanceId instanceId) const {
  for (uint8_t i = 0; i < targets_.count; ++i) {
    if (targets_.ids[i] == instanceId) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

uint32_t SceneRunner::stepTimeoutMs(InstanceId targetId,
                                    CommandType command) const {
  const DeviceRecord* record = devices_.find(targetId);
  const DriverId driverId =
      record != nullptr ? record->driverId : DriverId::Unknown;
  return commandTimeoutMs(driverId, command);
}

bool SceneRunner::shouldSkipStartStep(uint8_t startIndex) const {
  if (!retryingFailedStart_ || startIndex >= activeScene_.startCount) {
    return false;
  }
  return (progress_.startedStepMask & (SceneStepMask{1} << startIndex)) != 0;
}

bool SceneRunner::shouldSkipStopStep(uint8_t stopIndex) const {
  if (stopIndex >= activeScene_.stopCount) {
    return false;
  }
  const SceneStep& step = activeScene_.stopSteps[stopIndex];
  if (step.type != SceneStepType::Action || !commandBlindToggle(step.command)) {
    return false;
  }
  if (activeScene_.stopMode == SceneStopMode::Generated) {
    const int8_t startIdx = correspondingStartStepIndex(activeScene_, stopIndex);
    if (startIdx < 0) {
      return false;
    }
    return (progress_.startedStepMask &
            (SceneStepMask{1} << static_cast<uint8_t>(startIdx))) == 0;
  }
  // Custom Stop: skip a blind toggle only if the same (target, command) exists
  // in Start and none of those Start steps succeeded.
  bool foundMatchingStart = false;
  for (uint8_t i = 0; i < activeScene_.startCount; ++i) {
    const SceneStep& startStep = activeScene_.startSteps[i];
    if (startStep.type == SceneStepType::Action &&
        startStep.targetId == step.targetId &&
        startStep.command == step.command) {
      foundMatchingStart = true;
      if ((progress_.startedStepMask & (SceneStepMask{1} << i)) != 0) {
        return false;
      }
    }
  }
  return foundMatchingStart;
}

SceneRunStatus SceneRunner::prepare(SceneId sceneId) {
  if (busy()) {
    return SceneRunStatus::Busy;
  }
  if (progress_.phase == ScenePhase::Ready && progress_.sceneId == sceneId &&
      ownsTargets(targets_)) {
    return SceneRunStatus::Ok;
  }
  if (progress_.phase == ScenePhase::IdleArmed && progress_.sceneId == sceneId) {
    return SceneRunStatus::Ok;
  }
  const bool switchingScenes =
      holdsLinks() && progress_.sceneId != sceneId;
  const SceneRecord* record = registry_.find(sceneId);
  if (record == nullptr) {
    if (switchingScenes) cancel();
    return SceneRunStatus::InvalidScene;
  }
  if (!record->enabled) {
    if (switchingScenes) cancel();
    return SceneRunStatus::Disabled;
  }
  logSceneDefinition("prepare", *record);
  const SceneValidationStatus validation = validate(*record);
  if (validation != SceneValidationStatus::Ok) {
    logSceneAction("validation_failed", sceneId, 0, nullptr,
                   static_cast<int>(validation));
    if (switchingScenes) cancel();
    progress_ = SceneProgress{};
    progress_.sceneId = sceneId;
    progress_.phase = ScenePhase::Idle;
    progress_.lastStatus = SceneRunStatus::ValidationFailed;
    setDetail(validationDetail(validation));
    activeScene_ = *record;
    targets_ = TargetSet{};
    direction_ = Direction::None;
    resetTrackingState();
    resetWaveState();
    return SceneRunStatus::ValidationFailed;
  }
  TargetSet nextTargets;
  if (!collectTargets(*record, nextTargets)) {
    return SceneRunStatus::ValidationFailed;
  }

  if (switchingScenes) {
    // Transfer sequence ownership atomically: shared targets never become
    // idle eviction candidates between scenes. Only old-only resources are
    // released before the new target set is acquired.
    releaseTargetsExcept(targets_, nextTargets);
  }
  targets_ = nextTargets;

  activeScene_ = *record;
  progress_ = SceneProgress{};
  progress_.sceneId = sceneId;
  progress_.phase = ScenePhase::Connecting;
  progress_.stepCount = activeScene_.startCount;
  progress_.stepIndex = 0;
  progress_.stepResult = SceneStepResult::Pending;
  setDetail("Connecting");
  direction_ = Direction::Prepare;
  phaseStartedMs_ = 0;
  phaseTimeArmed_ = false;
  resetTrackingState();
  resetWaveState();

  if (!activateTargets(targets_)) {
    fail(SceneRunStatus::ActionFailed, "Activate failed");
    return SceneRunStatus::ActionFailed;
  }
  return SceneRunStatus::Ok;
}

SceneRunStatus SceneRunner::refreshPrepared(SceneId sceneId) {
  if (busy()) {
    return SceneRunStatus::Busy;
  }
  const SceneRecord* record = registry_.find(sceneId);
  if (record == nullptr) {
    return SceneRunStatus::InvalidScene;
  }
  if (progress_.sceneId != sceneId || !ownsTargets(targets_)) {
    return SceneRunStatus::Ok;
  }

  TargetSet nextTargets;
  if (validate(*record) != SceneValidationStatus::Ok ||
      !collectTargets(*record, nextTargets)) {
    return SceneRunStatus::ValidationFailed;
  }
  // Drop only sequence ownership, then reacquire through the same physical-
  // before-HA path used by prepare(). Ready physical sessions remain retained,
  // while an HA session can be stopped before a newly added BLE target needs
  // NimBLE's contiguous initialization allocation.
  releaseTargetsExcept(targets_, nextTargets);
  targets_ = nextTargets;
  activeScene_ = *record;
  resetWaveState();
  if (!activateTargets(targets_)) {
    fail(SceneRunStatus::ActionFailed, "Activate failed");
    return SceneRunStatus::ActionFailed;
  }
  progress_.stepCount = activeScene_.startCount;
  progress_.stepIndex = 0;
  progress_.lastStatus = SceneRunStatus::Ok;
  InstanceId waiting = kInvalidInstanceId;
  if (allTargetsConnected(targets_, waiting)) {
    progress_.phase = ScenePhase::Ready;
    progress_.connectTarget = kInvalidInstanceId;
    progress_.stepResult = SceneStepResult::Succeeded;
    clearDegraded();
    setDetail("Ready");
    direction_ = Direction::None;
  } else {
    progress_.phase = ScenePhase::Connecting;
    progress_.connectTarget = waiting;
    progress_.stepResult = SceneStepResult::Pending;
    setDetail("Connecting");
    direction_ = Direction::Prepare;
  }
  phaseStartedMs_ = 0;
  phaseTimeArmed_ = false;
  return SceneRunStatus::Ok;
}

SceneRunStatus SceneRunner::start(SceneId sceneId) {
  if (busy()) {
    return SceneRunStatus::Busy;
  }
  if (progress_.phase == ScenePhase::Failed && progress_.sceneId == sceneId &&
      progress_.startedStepMask != 0 && progress_.failedStartStepMask != 0) {
    return retryFailedStart();
  }
  const SceneRecord* record = registry_.find(sceneId);
  if (record == nullptr) {
    return SceneRunStatus::InvalidScene;
  }
  if (!record->enabled) {
    return SceneRunStatus::Disabled;
  }
  logSceneDefinition("start", *record);
  const SceneValidationStatus validation = validate(*record);
  if (validation != SceneValidationStatus::Ok) {
    logSceneAction("validation_failed", sceneId, 0, nullptr,
                   static_cast<int>(validation));
    return SceneRunStatus::ValidationFailed;
  }
  if (record->startCount == 0) {
    return SceneRunStatus::ValidationFailed;
  }

  const bool reusablePhase = progress_.phase == ScenePhase::Ready ||
                             progress_.phase == ScenePhase::Completed;
  InstanceId waiting = kInvalidInstanceId;
  const bool alreadyPrepared = reusablePhase &&
                               progress_.sceneId == sceneId &&
                               ownsTargets(targets_) &&
                               allTargetsConnected(targets_, waiting);
  if (!alreadyPrepared) {
    TargetSet nextTargets;
    if (!collectTargets(*record, nextTargets)) {
      return SceneRunStatus::ValidationFailed;
    }
    if (holdsLinks()) {
      releaseTargetsExcept(targets_, nextTargets);
    }
    targets_ = nextTargets;
  }

  activeScene_ = *record;
  resetTrackingState();
  resetWaveState();

  if (alreadyPrepared) {
    progress_.phase = ScenePhase::RunningStart;
    progress_.runningStart = true;
    progress_.stepCount = activeScene_.startCount;
    progress_.stepIndex = 0;
    progress_.stepResult = SceneStepResult::Running;
    progress_.lastStatus = SceneRunStatus::Ok;
    progress_.startedStepMask = 0;
    progress_.failedStartStepMask = 0;
    progress_.failedStopStepMask = 0;
    progress_.armedSinceMs = 0;
    progress_.confirmedRecordingCount = 0;
    progress_.unconfirmedTriggerCount = 0;
    progress_.droppedCount = 0;
    progress_.anyStopFailed = false;
    clearDegraded();
    setDetail("Starting");
    direction_ = Direction::Start;
    phaseStartedMs_ = 0;
    phaseTimeArmed_ = false;
    beginStep(0, false);
    return SceneRunStatus::Ok;
  }

  progress_ = SceneProgress{};
  progress_.sceneId = sceneId;
  progress_.phase = ScenePhase::Connecting;
  progress_.runningStart = true;
  progress_.stepCount = activeScene_.startCount;
  progress_.stepIndex = 0;
  progress_.stepResult = SceneStepResult::Running;
  setDetail("Connecting");
  direction_ = Direction::Start;
  phaseStartedMs_ = 0;
  phaseTimeArmed_ = false;

  if (!activateTargets(targets_)) {
    fail(SceneRunStatus::ActionFailed, "Activate failed");
    return SceneRunStatus::ActionFailed;
  }
  return SceneRunStatus::Ok;
}

SceneRunStatus SceneRunner::retryFailedStart() {
  if (busy()) {
    return SceneRunStatus::Busy;
  }
  if (progress_.phase != ScenePhase::Failed ||
      progress_.sceneId == kInvalidSceneId ||
      activeScene_.startCount == 0) {
    return SceneRunStatus::InvalidScene;
  }
  const SceneStepMask allStartMask =
      activeScene_.startCount >= 32
          ? ~SceneStepMask{0}
          : ((SceneStepMask{1} << activeScene_.startCount) - 1u);
  if ((progress_.startedStepMask & allStartMask) == allStartMask) {
    return SceneRunStatus::InvalidScene;
  }

  resetWaveState();
  retryingFailedStart_ = true;
  progress_.failedStartStepMask = 0;
  progress_.runningStart = true;
  progress_.stepIndex = 0;
  progress_.stepCount = activeScene_.startCount;
  progress_.stepResult = SceneStepResult::Running;
  progress_.lastStatus = SceneRunStatus::Ok;
  clearDegraded();
  direction_ = Direction::Start;
  phaseStartedMs_ = 0;
  phaseTimeArmed_ = false;

  InstanceId waiting = kInvalidInstanceId;
  if (!ownsTargets(targets_)) {
    if (!activateTargets(targets_)) {
      fail(SceneRunStatus::ActionFailed, "Reconnect failed");
      return SceneRunStatus::ActionFailed;
    }
    progress_.phase = ScenePhase::Connecting;
    setDetail("Reconnecting");
    return SceneRunStatus::Ok;
  }
  if (!allTargetsConnected(targets_, waiting)) {
    progress_.phase = ScenePhase::Connecting;
    progress_.connectTarget = waiting;
    setDetail("Reconnecting");
    return SceneRunStatus::Ok;
  }

  progress_.phase = ScenePhase::RunningStart;
  setDetail("Retrying");
  beginStep(0, false);
  return SceneRunStatus::Ok;
}

SceneRunStatus SceneRunner::stop() {
  if (progress_.phase == ScenePhase::RunningStop) {
    return SceneRunStatus::Busy;
  }
  if (progress_.sceneId == kInvalidSceneId) {
    return SceneRunStatus::InvalidScene;
  }
  if (progress_.phase != ScenePhase::IdleArmed &&
      progress_.phase != ScenePhase::Failed &&
      progress_.phase != ScenePhase::RunningStart &&
      progress_.phase != ScenePhase::Connecting) {
    return SceneRunStatus::InvalidScene;
  }
  // Preparing (not yet Ready) must not jump into Stop mid-connect-for-prepare.
  if (progress_.phase == ScenePhase::Connecting &&
      direction_ == Direction::Prepare) {
    return SceneRunStatus::InvalidScene;
  }
  if (activeScene_.stopCount == 0) {
    finishStop(SceneRunStatus::Ok);
    return SceneRunStatus::Ok;
  }

  // Abort all in-flight Start actions and move to Stop while holding links.
  // Requests and driver transactions must be superseded together so delayed
  // compound stages cannot undo generated Stop actions.
  if (progress_.phase == ScenePhase::RunningStart) {
    cancelActiveWaveCommands();
  } else {
    resetWaveState();
  }
  retryingFailedStart_ = false;
  firstStopFailureStatus_ = SceneRunStatus::Ok;
  firstStopFailureDetail_[0] = '\0';
  progress_.failedStopStepMask = 0;
  progress_.anyStopFailed = false;
  direction_ = Direction::Stop;
  progress_.phase = ScenePhase::RunningStop;
  progress_.runningStart = false;
  progress_.stepIndex = 0;
  progress_.stepCount = activeScene_.stopCount;
  progress_.stepResult = SceneStepResult::Running;
  progress_.lastStatus = SceneRunStatus::Ok;
  setDetail("Stopping");
  phaseStartedMs_ = 0;
  phaseTimeArmed_ = false;

  if (!ownsTargets(targets_)) {
    if (!activateTargets(targets_)) {
      fail(SceneRunStatus::ActionFailed, "Reconnect failed");
      return SceneRunStatus::ActionFailed;
    }
    progress_.phase = ScenePhase::Connecting;
    setDetail("Reconnecting");
  } else {
    beginStep(0, false);
  }
  return SceneRunStatus::Ok;
}

void SceneRunner::cancel() {
  cancelActiveWaveCommands();
  progress_ = SceneProgress{};
  progress_.lastStatus = SceneRunStatus::Canceled;
  progress_.phase = ScenePhase::Idle;
  progress_.stepResult = SceneStepResult::Skipped;
  setDetail("Canceled");
  direction_ = Direction::None;
  phaseStartedMs_ = 0;
  phaseTimeArmed_ = false;
  homeAssistantDeferred_ = false;
  homeAssistantEarly_ = false;
  homeAssistantPreparation_ = false;
  resetTrackingState();
  releaseTargets(targets_);
  targets_ = TargetSet{};
  activeScene_ = SceneRecord{};
  clearJournal();
}

uint8_t SceneRunner::activeStepCount() const {
  if (direction_ == Direction::Start) return activeScene_.startCount;
  if (direction_ == Direction::Stop) return activeScene_.stopCount;
  return 0;
}

const SceneStep* SceneRunner::stepAt(uint8_t index) const {
  if (direction_ == Direction::Start) {
    return index < activeScene_.startCount ? &activeScene_.startSteps[index]
                                           : nullptr;
  }
  if (direction_ == Direction::Stop) {
    return index < activeScene_.stopCount ? &activeScene_.stopSteps[index]
                                          : nullptr;
  }
  return nullptr;
}

const SceneStep* SceneRunner::currentStep() const {
  return stepAt(progress_.stepIndex);
}

void SceneRunner::recordStopFailure(SceneRunStatus status, InstanceId targetId,
                                    const char* prefix) {
  progress_.anyStopFailed = true;
  const DeviceRecord* record = devices_.find(targetId);
  char detail[48];
  if (record != nullptr && record->displayName[0] != '\0') {
    std::snprintf(detail, sizeof(detail), "%s: %s", prefix,
                  record->displayName);
  } else {
    std::snprintf(detail, sizeof(detail), "%s", prefix);
  }
  if (firstStopFailureStatus_ == SceneRunStatus::Ok) {
    firstStopFailureStatus_ = status;
    copyText(firstStopFailureDetail_, detail);
  }
  setDegraded(detail);
}

void SceneRunner::onWaveStepSucceeded(const WaveSlot& slot) {
  const SceneStep* step = stepAt(slot.stepIndex);
  const DeviceRuntimeState runtime = devices_.runtimeState(slot.targetId);
  logSceneAction("step_succeeded", progress_.sceneId, slot.stepIndex, step, 0,
                 &runtime);
  if (direction_ == Direction::Start) {
    progress_.startedStepMask |= (SceneStepMask{1} << slot.stepIndex);
    progress_.failedStartStepMask &= ~(SceneStepMask{1} << slot.stepIndex);
    const int idx = targetIndex(slot.targetId);
    if (idx >= 0) {
      if (slot.command == CommandType::RecordStart) {
        targetExpectedRecording_[idx] = true;
        targetTriggeredUnconfirmed_[idx] = false;
        if (runtime.recordingConfirmed && runtime.recording) {
          targetSawConfirmedRecording_[idx] = true;
        }
      } else if (slot.command == CommandType::RecordStop) {
        targetExpectedRecording_[idx] = false;
        targetSawConfirmedRecording_[idx] = false;
      } else if (slot.command == CommandType::RecordTrigger) {
        targetTriggeredUnconfirmed_[idx] = true;
      }
    }
    writeRtcJournal(progress_.sceneId, true, progress_.startedStepMask);
  } else if (direction_ == Direction::Stop) {
    const int8_t startIdx =
        correspondingStartStepIndex(activeScene_, slot.stepIndex);
    if (startIdx >= 0) {
      progress_.startedStepMask &=
          ~(SceneStepMask{1} << static_cast<uint8_t>(startIdx));
    } else if (activeScene_.stopMode == SceneStopMode::Custom &&
               commandBlindToggle(slot.command)) {
      for (uint8_t i = 0; i < activeScene_.startCount; ++i) {
        const SceneStep& startStep = activeScene_.startSteps[i];
        if (startStep.type == SceneStepType::Action &&
            startStep.targetId == slot.targetId &&
            startStep.command == slot.command) {
          progress_.startedStepMask &= ~(SceneStepMask{1} << i);
        }
      }
    }
    const int idx = targetIndex(slot.targetId);
    if (idx >= 0) {
      if (slot.command == CommandType::RecordStop ||
          slot.command == CommandType::RecordTrigger) {
        targetExpectedRecording_[idx] = false;
        targetSawConfirmedRecording_[idx] = false;
        targetTriggeredUnconfirmed_[idx] = false;
      }
    }
  }
}

void SceneRunner::onWaveStepFailed(const WaveSlot& slot, SceneRunStatus status,
                                   const char* prefix) {
  const SceneStep* step = stepAt(slot.stepIndex);
  const DeviceRuntimeState runtime = devices_.runtimeState(slot.targetId);
  logSceneAction("step_failed", progress_.sceneId, slot.stepIndex, step,
                 static_cast<int>(status), &runtime);
  if (direction_ == Direction::Start) {
    progress_.failedStartStepMask |= (SceneStepMask{1} << slot.stepIndex);
    if (!waveHadFailure_) {
      waveHadFailure_ = true;
      waveFailureStatus_ = status;
      const DeviceRecord* record = devices_.find(slot.targetId);
      if (record != nullptr && record->displayName[0] != '\0') {
        std::snprintf(waveFailureDetail_, sizeof(waveFailureDetail_), "%s: %s",
                      prefix, record->displayName);
      } else {
        copyText(waveFailureDetail_, prefix);
      }
    }
  } else if (direction_ == Direction::Stop) {
    // Best-effort Stop: record the failure and continue stopping all remaining
    // targets so surviving cameras/recorders are never left rolling.
    progress_.failedStopStepMask |= (SceneStepMask{1} << slot.stepIndex);
    recordStopFailure(status, slot.targetId, prefix);
  }
}

void SceneRunner::dispatchWave(uint32_t nowMs, bool hasNowMs) {
  wavePendingMask_ = 0;
  waveHadFailure_ = false;
  waveFailureStatus_ = SceneRunStatus::Ok;
  waveFailureDetail_[0] = '\0';

  for (uint8_t w = 0; w < waveCount_; ++w) {
    WaveSlot& slot = waveSlots_[w];
    const SceneStep* step = stepAt(slot.stepIndex);
    if (step == nullptr || step->type != SceneStepType::Action) {
      continue;
    }
    slot.targetId = step->targetId;
    slot.command = step->command;
    slot.timeoutMs = stepTimeoutMs(step->targetId, step->command);
    slot.requestId = 0;
    slot.startedMs = hasNowMs ? nowMs : 0;
    slot.timeArmed = hasNowMs;
    slot.waitingForResult = false;
    slot.waitingForConfirmation = false;

    const DeviceRuntimeState before = devices_.runtimeState(step->targetId);
    logSceneAction("dispatch", progress_.sceneId, slot.stepIndex, step, 0,
                   &before);
    if (direction_ == Direction::Stop &&
        (before.link != LinkState::Connected || !before.protocolReady)) {
      onWaveStepFailed(slot, SceneRunStatus::ActionFailed, "Disconnected");
      continue;
    }
    if (!executor_.enqueue(*step, slot.requestId)) {
      onWaveStepFailed(slot, SceneRunStatus::ActionFailed, "Queue full");
      continue;
    }
    slot.waitingForResult = true;
    wavePendingMask_ |= (1u << w);
  }

  if (wavePendingMask_ == 0) {
    finishWave(nowMs, hasNowMs);
    return;
  }

  progress_.stepResult = SceneStepResult::Running;
  char detail[48];
  if (waveCount_ == 1) {
    std::snprintf(detail, sizeof(detail), "Step %u",
                  static_cast<unsigned>(waveSlots_[0].stepIndex + 1));
  } else {
    std::snprintf(detail, sizeof(detail), "Steps %u-%u",
                  static_cast<unsigned>(waveSlots_[0].stepIndex + 1),
                  static_cast<unsigned>(waveSlots_[waveCount_ - 1].stepIndex + 1));
  }
  setDetail(detail);
}

void SceneRunner::finishWave(uint32_t nowMs, bool hasNowMs) {
  const bool hadStartFailure =
      direction_ == Direction::Start && waveHadFailure_;
  const SceneRunStatus failureStatus = waveFailureStatus_;
  char failureDetail[48];
  copyText(failureDetail, waveFailureDetail_);
  const uint8_t nextIndex = waveEndIndex_;

  resetWaveState();

  if (hadStartFailure) {
    fail(failureStatus,
         failureDetail[0] != '\0' ? failureDetail : "Action failed");
    return;
  }

  progress_.stepResult = SceneStepResult::Succeeded;
  progress_.stepIndex = nextIndex;
  beginStep(nowMs, hasNowMs);
}

void SceneRunner::beginStep(uint32_t nowMs, bool hasNowMs) {
  const uint8_t count = activeStepCount();
  while (progress_.stepIndex < count) {
    if (direction_ == Direction::Start &&
        shouldSkipStartStep(progress_.stepIndex)) {
      ++progress_.stepIndex;
      continue;
    }
    if (direction_ == Direction::Stop &&
        shouldSkipStopStep(progress_.stepIndex)) {
      const SceneStep* skipped = stepAt(progress_.stepIndex);
      logSceneAction("skip_unstarted_toggle", progress_.sceneId,
                     progress_.stepIndex, skipped, 0);
      ++progress_.stepIndex;
      continue;
    }
    break;
  }

  const SceneStep* step = currentStep();
  if (step == nullptr) {
    if (direction_ == Direction::Start) {
      progress_.phase = ScenePhase::IdleArmed;
      progress_.runningStart = false;
      progress_.stepResult = SceneStepResult::Succeeded;
      progress_.lastStatus = SceneRunStatus::Ok;
      progress_.armedSinceMs = hasNowMs ? nowMs : 0;
      armedTimeArmed_ = hasNowMs;
      direction_ = Direction::None;
      retryingFailedStart_ = false;
      resetWaveState();
      writeRtcJournal(progress_.sceneId, true, progress_.startedStepMask);
      updateHealthAndStatus();
    } else {
      finishStop(progress_.anyStopFailed ? firstStopFailureStatus_
                                         : SceneRunStatus::Ok);
    }
    return;
  }

  progress_.stepResult = SceneStepResult::Running;
  if (step->type == SceneStepType::Wait) {
    resetWaveState();
    waveEndIndex_ = static_cast<uint8_t>(progress_.stepIndex + 1);
    waitArmed_ = hasNowMs;
    waitUntilMs_ = hasNowMs ? nowMs + step->waitMs : 0;
    char detail[48];
    std::snprintf(detail, sizeof(detail), "Wait %u ms",
                  static_cast<unsigned>(step->waitMs));
    setDetail(detail);
    return;
  }

  // Batch consecutive parallelSafe actions targeting distinct devices into one
  // concurrent wave; any Wait, non-parallelSafe action, skipped step, or
  // repeated device target closes the wave and preserves sequential order.
  resetWaveState();
  waveSlots_[0].stepIndex = progress_.stepIndex;
  waveSlots_[0].targetId = step->targetId;
  waveCount_ = 1;
  if (commandParallelSafe(step->command)) {
    for (uint8_t next = static_cast<uint8_t>(progress_.stepIndex + 1);
         next < count && waveCount_ < kMaxWaveSteps; ++next) {
      if (direction_ == Direction::Start && shouldSkipStartStep(next)) {
        break;
      }
      if (direction_ == Direction::Stop && shouldSkipStopStep(next)) {
        break;
      }
      const SceneStep* candidate = stepAt(next);
      if (candidate == nullptr || candidate->type != SceneStepType::Action ||
          !commandParallelSafe(candidate->command)) {
        break;
      }
      bool duplicateTarget = false;
      for (uint8_t w = 0; w < waveCount_; ++w) {
        if (waveSlots_[w].targetId == candidate->targetId) {
          duplicateTarget = true;
          break;
        }
      }
      if (duplicateTarget) {
        break;
      }
      waveSlots_[waveCount_].stepIndex = next;
      waveSlots_[waveCount_].targetId = candidate->targetId;
      ++waveCount_;
    }
  }
  waveEndIndex_ = static_cast<uint8_t>(waveSlots_[waveCount_ - 1].stepIndex + 1);
  phaseStartedMs_ = hasNowMs ? nowMs : 0;
  phaseTimeArmed_ = hasNowMs;
  dispatchWave(nowMs, hasNowMs);
}

void SceneRunner::advanceStep(uint32_t nowMs) {
  if (direction_ == Direction::Start && progress_.stepIndex < activeScene_.startCount) {
    progress_.startedStepMask |= (SceneStepMask{1} << progress_.stepIndex);
  }
  progress_.stepResult = SceneStepResult::Succeeded;
  ++progress_.stepIndex;
  resetWaveState();
  beginStep(nowMs, true);
}

void SceneRunner::updateHealthAndStatus() {
  uint8_t confirmed = 0;
  uint8_t unconfirmed = 0;
  uint8_t dropped = 0;
  InstanceId firstDropped = kInvalidInstanceId;
  InstanceId firstStopped = kInvalidInstanceId;

  for (uint8_t i = 0; i < targets_.count; ++i) {
    const InstanceId id = targets_.ids[i];
    const DeviceRuntimeState runtime = devices_.runtimeState(id);
    if (runtime.link != LinkState::Connected || !runtime.protocolReady) {
      ++dropped;
      if (firstDropped == kInvalidInstanceId) {
        firstDropped = id;
      }
      continue;
    }
    if (runtime.recordingConfirmed && runtime.recording) {
      ++confirmed;
      targetSawConfirmedRecording_[i] = true;
    } else if (progress_.phase == ScenePhase::IdleArmed) {
      if (targetExpectedRecording_[i] && runtime.recordingConfirmed &&
          !runtime.recording) {
        if (firstStopped == kInvalidInstanceId) {
          firstStopped = id;
        }
      } else if (targetTriggeredUnconfirmed_[i] ||
                 (targetExpectedRecording_[i] && !runtime.recordingConfirmed)) {
        ++unconfirmed;
      }
    }
  }

  progress_.confirmedRecordingCount = confirmed;
  progress_.unconfirmedTriggerCount = unconfirmed;
  progress_.droppedCount = dropped;

  if (firstDropped != kInvalidInstanceId) {
    const DeviceRecord* record = devices_.find(firstDropped);
    char text[64];
    std::snprintf(text, sizeof(text), "Dropped: %s",
                  record != nullptr ? record->displayName : "?");
    setDegraded(text);
    return;
  }
  if (firstStopped != kInvalidInstanceId) {
    const DeviceRecord* record = devices_.find(firstStopped);
    char text[64];
    std::snprintf(text, sizeof(text), "Stopped: %s",
                  record != nullptr ? record->displayName : "?");
    setDegraded(text);
    return;
  }

  clearDegraded();
  if (progress_.phase == ScenePhase::Ready) {
    setDetail("Ready");
  } else if (progress_.phase == ScenePhase::IdleArmed) {
    if (confirmed > 0) {
      setDetail("Recording");
    } else if (unconfirmed > 0) {
      setDetail("Triggered");
    } else {
      setDetail("Active");
    }
  }
}

void SceneRunner::tick(uint32_t nowMs) {
  if (progress_.phase == ScenePhase::Idle ||
      progress_.phase == ScenePhase::Completed) {
    return;
  }

  if (progress_.phase == ScenePhase::Ready ||
      progress_.phase == ScenePhase::IdleArmed) {
    if (progress_.phase == ScenePhase::IdleArmed && !armedTimeArmed_) {
      progress_.armedSinceMs = nowMs;
      armedTimeArmed_ = true;
    }
    updateHealthAndStatus();
    return;
  }

  if (progress_.phase == ScenePhase::Failed) {
    return;
  }

  if (!phaseTimeArmed_) {
    phaseStartedMs_ = nowMs;
    phaseTimeArmed_ = true;
  }

  if (progress_.phase == ScenePhase::Connecting) {
    InstanceId rejected = kInvalidInstanceId;
    if (anyTargetRejected(targets_, rejected)) {
      failRejectedTarget(rejected);
      return;
    }
  }

  if (progress_.phase == ScenePhase::Connecting && homeAssistantDeferred_) {
    InstanceId waiting = kInvalidInstanceId;
    if (!allPhysicalTargetsConnected(targets_, waiting)) {
      if (progress_.connectTarget != waiting) {
        const DeviceRuntimeState runtime = devices_.runtimeState(waiting);
        logSceneAction("waiting_for_target", progress_.sceneId, 0, nullptr,
                       static_cast<int>(waiting), &runtime);
      }
      progress_.connectTarget = waiting;
      const DeviceRecord* record = devices_.find(waiting);
      char detail[48];
      std::snprintf(detail, sizeof(detail), "Connect %s",
                    record != nullptr ? record->displayName : "?");
      setDetail(detail);
      if (static_cast<uint32_t>(nowMs - phaseStartedMs_) >=
          CONFIG_SCENE_PHYSICAL_CONNECT_TIMEOUT_MS) {
        fail(SceneRunStatus::ConnectTimeout, "Connect timeout");
        return;
      }
      // The physical-first order protects NimBLE's contiguous initialization
      // allocation. Once the platform reports that the BLE runtime is up and
      // enough heap remains, Wi-Fi may start while the peripherals are still
      // waking instead of waiting for the slowest of them. Throttled to 250 ms
      // to avoid continuous heap-walk locking on ESP32.
      if (earlyNetworkPolicy_ != nullptr &&
          (!earlyPolicyChecked_ ||
           static_cast<uint32_t>(nowMs - lastEarlyPolicyCheckMs_) >=
               kEarlyNetworkPolicyIntervalMs)) {
        earlyPolicyChecked_ = true;
        lastEarlyPolicyCheckMs_ = nowMs;
        if (earlyNetworkPolicy_()) {
          homeAssistantDeferred_ = false;
          homeAssistantEarly_ = true;
          homeAssistantStartedMs_ = nowMs;
          if (!activateDeferredHomeAssistantTargets()) {
            releaseTargets(targets_);
            fail(SceneRunStatus::ActionFailed, "Activate failed");
            return;
          }
          // The remaining physical wait keeps its own cold-start budget.
          homeAssistantPreparation_ = false;
          logSceneAction("home_assistant_early", progress_.sceneId, 0, nullptr,
                         0);
        }
      }
      return;
    }
    // Physical BLE preparation has its own cold-start budget. Once it
    // succeeds, give deferred Wi-Fi/WebSocket setup a fresh timeout instead
    // of charging it for the AK-BT1 or camera wake interval.
    phaseStartedMs_ = nowMs;
    phaseTimeArmed_ = true;
    homeAssistantDeferred_ = false;
    if (!activateDeferredHomeAssistantTargets()) {
      releaseTargets(targets_);
      fail(SceneRunStatus::ActionFailed, "Activate failed");
      return;
    }
  }

  if (progress_.phase == ScenePhase::Connecting) {
    InstanceId waiting = kInvalidInstanceId;
    if (allTargetsConnected(targets_, waiting)) {
      progress_.connectTarget = kInvalidInstanceId;
      if (direction_ == Direction::Stop) {
        progress_.phase = ScenePhase::RunningStop;
        setDetail("Stopping");
        beginStep(nowMs, true);
      } else if (direction_ == Direction::Prepare) {
        progress_.phase = ScenePhase::Ready;
        progress_.stepResult = SceneStepResult::Succeeded;
        progress_.lastStatus = SceneRunStatus::Ok;
        clearDegraded();
        setDetail("Ready");
        studio::ble::logTiming("sequence", studio::ble::kInvalidLinkHandle,
                               "all_targets_ready",
                               nowMs - phaseStartedMs_,
                               nowMs - phaseStartedMs_, "ok");
        direction_ = Direction::None;
        phaseStartedMs_ = nowMs;
        phaseTimeArmed_ = true;
        updateHealthAndStatus();
      } else {
        progress_.phase = ScenePhase::RunningStart;
        setDetail(retryingFailedStart_ ? "Retrying" : "Starting");
        beginStep(nowMs, true);
      }
      return;
    }
    if (progress_.connectTarget != waiting) {
      const DeviceRuntimeState runtime = devices_.runtimeState(waiting);
      logSceneAction("waiting_for_target", progress_.sceneId, 0, nullptr,
                     static_cast<int>(waiting), &runtime);
    }
    progress_.connectTarget = waiting;
    const DeviceRecord* record = devices_.find(waiting);
    char detail[48];
    std::snprintf(detail, sizeof(detail), "Connect %s",
                  record != nullptr ? record->displayName : "?");
    setDetail(detail);
    InstanceId physicalWaiting = kInvalidInstanceId;
    const bool physicalPending =
        !allPhysicalTargetsConnected(targets_, physicalWaiting);
    if (physicalPending) {
      const uint32_t connectTimeoutMs =
          homeAssistantPreparation_ ? CONFIG_SCENE_CONNECT_TIMEOUT_MS
                                    : CONFIG_SCENE_PHYSICAL_CONNECT_TIMEOUT_MS;
      if (static_cast<uint32_t>(nowMs - phaseStartedMs_) >= connectTimeoutMs) {
        fail(SceneRunStatus::ConnectTimeout, "Connect timeout");
      }
      return;
    }
    // Only network targets remain. An early-started HA still gets the full
    // network budget measured from whichever came later: its own start, or
    // the moment the physical targets stopped competing for the radio.
    if (physicalReadyMs_ == 0) physicalReadyMs_ = nowMs;
    uint32_t networkStartedMs = phaseStartedMs_;
    if (homeAssistantEarly_) {
      networkStartedMs =
          static_cast<int32_t>(physicalReadyMs_ - homeAssistantStartedMs_) > 0
              ? physicalReadyMs_
              : homeAssistantStartedMs_;
    }
    if (static_cast<uint32_t>(nowMs - networkStartedMs) >=
        CONFIG_SCENE_CONNECT_TIMEOUT_MS) {
      fail(SceneRunStatus::ConnectTimeout, "Connect timeout");
    }
    return;
  }

  if (progress_.phase != ScenePhase::RunningStart &&
      progress_.phase != ScenePhase::RunningStop) {
    return;
  }

  const SceneStep* step = currentStep();
  if (step == nullptr) {
    beginStep(nowMs, true);
    return;
  }

  if (step->type == SceneStepType::Wait) {
    if (!waitArmed_) {
      waitUntilMs_ = nowMs + step->waitMs;
      waitArmed_ = true;
    }
    if (static_cast<int32_t>(nowMs - waitUntilMs_) >= 0) {
      advanceStep(nowMs);
    }
    return;
  }

  if (waveCount_ == 0) {
    beginStep(nowMs, true);
    return;
  }

  for (uint8_t w = 0; w < waveCount_; ++w) {
    if ((wavePendingMask_ & (1u << w)) == 0) {
      continue;
    }
    WaveSlot& slot = waveSlots_[w];
    if (!slot.timeArmed) {
      slot.startedMs = nowMs;
      slot.timeArmed = true;
    }

    if (slot.waitingForConfirmation) {
      const DeviceRuntimeState runtime = devices_.runtimeState(slot.targetId);
      if (!runtime.commandPending) {
        slot.waitingForConfirmation = false;
        wavePendingMask_ &= ~(1u << w);
        if (runtime.commandFailed) {
          onWaveStepFailed(slot, SceneRunStatus::ActionFailed,
                           "Confirmation failed");
        } else {
          onWaveStepSucceeded(slot);
        }
        continue;
      }
      if (static_cast<uint32_t>(nowMs - slot.startedMs) >= slot.timeoutMs) {
        executor_.cancel(slot.requestId, slot.targetId);
        slot.waitingForConfirmation = false;
        wavePendingMask_ &= ~(1u << w);
        onWaveStepFailed(slot, SceneRunStatus::ActionTimeout,
                         "Confirmation timeout");
      }
      continue;
    }

    if (slot.waitingForResult) {
      CommandResult result;
      if (devices_.takeResult(slot.requestId, result)) {
        slot.waitingForResult = false;
        const DeviceRuntimeState runtime = devices_.runtimeState(slot.targetId);
        const SceneStep* waveStep = stepAt(slot.stepIndex);
        logSceneAction("dispatch_result", progress_.sceneId, slot.stepIndex,
                       waveStep, static_cast<int>(result.status), &runtime);
        if (result.status != CommandStatus::Succeeded) {
          wavePendingMask_ &= ~(1u << w);
          onWaveStepFailed(slot, SceneRunStatus::ActionFailed,
                           "Action failed");
          continue;
        }
        if (runtime.commandPending) {
          slot.waitingForConfirmation = true;
        } else {
          wavePendingMask_ &= ~(1u << w);
          onWaveStepSucceeded(slot);
        }
        continue;
      }
      if (static_cast<uint32_t>(nowMs - slot.startedMs) >= slot.timeoutMs) {
        executor_.cancel(slot.requestId, slot.targetId);
        slot.waitingForResult = false;
        wavePendingMask_ &= ~(1u << w);
        onWaveStepFailed(slot, SceneRunStatus::ActionTimeout,
                         "Action timeout");
      }
    }
  }

  if (wavePendingMask_ == 0) {
    finishWave(nowMs, true);
  }
}

}  // namespace studio
