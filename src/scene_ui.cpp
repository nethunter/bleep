#include "scene_ui.h"

#include <Arduino.h>
#include <lvgl.h>

#include <cstdio>
#include <cstring>

#include "assets/ui_icons.h"
#include "core/command_traits.h"
#include "core/device_manager.h"
#include "core/driver_catalog.h"
#include "core/panel_settings.h"
#include "core/scene_service.h"
#include "fonts/ui_fonts.h"
#include "haptic_feedback.h"
#include "ui.h"
#include "ui/picker_shell.h"
#include "ui/round_page.h"
#include "ui/title_marquee.h"

namespace scene_ui {
namespace {

constexpr uint32_t kColBg = 0x05070A;
constexpr uint32_t kColPanel = 0x12161D;
constexpr uint32_t kColAccent = 0x35C7F2;
constexpr uint32_t kColText = 0xF3F4F6;
constexpr uint32_t kColMuted = 0x8A94A6;
constexpr uint32_t kColDanger = 0xF26D6D;
constexpr uint32_t kColOk = 0x3DDC97;
constexpr uint32_t kColConnecting = 0x35C7F2;
constexpr uint32_t kColTallyRed = 0xE53935;
constexpr uint32_t kColTallyAlert = 0xFF2D2D;
constexpr uint32_t kColWarn = 0xF2B84B;
constexpr uint32_t kColWarnAction = 0xC67A18;
constexpr uint32_t kCutConfirmWindowMs = 3000;
constexpr uint32_t kCutHoldMs = 500;

enum class View : uint8_t { List, Run, Edit };

View view = View::List;
bool visible = false;
bool borrowedDeviceOpen = false;
studio::SceneId currentScene = studio::kInvalidSceneId;
studio::SceneId lastUsedScene = studio::kInvalidSceneId;
bool editingStart = true;
bool creatingScene = false;
constexpr uint8_t kNoStepIndex = 0xff;
uint8_t editingStepIndex = kNoStepIndex;
bool confirmUseGenerated = false;
uint32_t lastRefreshMs = 0;

bool armAutoStart = false;
studio::SceneId armedAutoStartScene = studio::kInvalidSceneId;
uint32_t cutConfirmUntilMs = 0;
bool stopHolding = false;
uint32_t stopHoldStartedMs = 0;
bool stopHoldTriggered = false;

enum class TallyMode : uint8_t { Off, ConfirmedRed, Amber, AlertPulse };
TallyMode activeTallyMode = TallyMode::Off;

lv_obj_t* scrList = nullptr;
lv_obj_t* scrRun = nullptr;
lv_obj_t* scrEdit = nullptr;
lv_obj_t* listBody = nullptr;
lv_obj_t* tallyRing = nullptr;
lv_obj_t* runTitle = nullptr;
lv_obj_t* runPhase = nullptr;
lv_obj_t* runDetail = nullptr;
lv_obj_t* runChipRow = nullptr;
lv_obj_t* startButton = nullptr;
lv_obj_t* stopButton = nullptr;
lv_obj_t* prepareCancelButton = nullptr;
lv_obj_t* settingsButton = nullptr;
lv_obj_t* settingsOverlay = nullptr;
lv_obj_t* settingsTitle = nullptr;
lv_obj_t* settingsBody = nullptr;
lv_obj_t* recordingGuardOverlay = nullptr;
bool deleteSceneArmed = false;
lv_obj_t* editBody = nullptr;
lv_obj_t* editTitle = nullptr;
lv_obj_t* editAdvanceButton = nullptr;

enum class ChipState : uint8_t {
  Unknown,
  Disconnected,
  Connecting,
  Ready,
  RecordingConfirmed,
  RecordingUnconfirmed,
  Dropped,
  Failed,
};

struct RunChip {
  studio::InstanceId instanceId = studio::kInvalidInstanceId;
  lv_obj_t* button = nullptr;
  lv_obj_t* icon = nullptr;
  lv_obj_t* ring = nullptr;
  lv_obj_t* recDot = nullptr;
  ChipState state = ChipState::Unknown;
};

RunChip runChips[CONFIG_MAX_ACTIVE_INSTANCES] = {};
uint8_t runChipCount = 0;

void styleScreen(lv_obj_t* object) {
  lv_obj_set_style_bg_color(object, lv_color_hex(kColBg), 0);
  lv_obj_set_style_text_color(object, lv_color_hex(kColText), 0);
  lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);
}

lv_obj_t* makeButton(lv_obj_t* parent, const char* text, lv_event_cb_t callback,
                     uint32_t color = kColPanel) {
  lv_obj_t* button = lv_btn_create(parent);
  lv_obj_set_style_bg_color(button, lv_color_hex(color), 0);
  lv_obj_set_style_radius(button, 8, 0);
  lv_obj_set_style_shadow_width(button, 0, 0);
  lv_obj_t* label = lv_label_create(button);
  lv_label_set_text(label, text);
  lv_obj_set_style_text_font(label, UI_FONT_14, 0);
  lv_obj_set_style_text_color(label, lv_color_hex(kColText), 0);
  lv_obj_center(label);
  if (callback != nullptr) {
    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, nullptr);
  }
  return button;
}

studio::SceneId eventScene(lv_event_t* event) {
  return static_cast<studio::SceneId>(
      reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
}

studio::InstanceId eventInstance(lv_event_t* event) {
  return static_cast<studio::InstanceId>(
      reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
}

const lv_img_dsc_t* categoryIcon(studio::DeviceType type) {
  switch (type) {
    case studio::DeviceType::Motion:
      return &ui_icon_cat_motion;
    case studio::DeviceType::Light:
      return &ui_icon_cat_lights;
    case studio::DeviceType::Camera:
      return &ui_icon_cat_cameras;
    case studio::DeviceType::Recorder:
      return &ui_icon_cat_recorders;
    case studio::DeviceType::Switch:
      return &ui_icon_cat_switches;
    case studio::DeviceType::Action:
      return &ui_icon_devices;
    case studio::DeviceType::Unknown:
      return &ui_icon_devices;
  }
  return &ui_icon_devices;
}

void setChipBorderOpacity(void* object, int32_t value) {
  lv_obj_set_style_border_opa(static_cast<lv_obj_t*>(object),
                              static_cast<lv_opa_t>(value), 0);
}

void stopChipAnimation(RunChip& chip) {
  if (chip.ring != nullptr) {
    lv_anim_del(chip.ring, setChipBorderOpacity);
  }
}

const char* phaseText(studio::ScenePhase phase) {
  switch (phase) {
    case studio::ScenePhase::Idle:
      return "Idle";
    case studio::ScenePhase::Connecting:
      return "Connecting";
    case studio::ScenePhase::Ready:
      return "Ready";
    case studio::ScenePhase::RunningStart:
      return "Starting";
    case studio::ScenePhase::IdleArmed:
      return "Recording";
    case studio::ScenePhase::RunningStop:
      return "Stopping";
    case studio::ScenePhase::Failed:
      return "Failed";
    case studio::ScenePhase::Completed:
      return "Done";
  }
  return "Idle";
}

uint32_t phaseColor(studio::ScenePhase phase, bool targetsReady) {
  if (!targetsReady &&
      (phase == studio::ScenePhase::Ready ||
       phase == studio::ScenePhase::IdleArmed ||
       phase == studio::ScenePhase::Completed)) {
    return kColDanger;
  }
  switch (phase) {
    case studio::ScenePhase::Connecting:
    case studio::ScenePhase::RunningStart:
    case studio::ScenePhase::RunningStop:
      return kColAccent;
    case studio::ScenePhase::Ready:
    case studio::ScenePhase::Completed:
      return kColOk;
    case studio::ScenePhase::IdleArmed:
    case studio::ScenePhase::Failed:
      return kColDanger;
    case studio::ScenePhase::Idle:
      return kColMuted;
  }
  return kColMuted;
}

void formatStep(char* buffer, size_t capacity, const studio::SceneStep& step) {
  if (step.type == studio::SceneStepType::Wait) {
    std::snprintf(buffer, capacity, "Wait %ums",
                  static_cast<unsigned>(step.waitMs));
    return;
  }
  const studio::DeviceRecord* device = studio::devices().find(step.targetId);
  const char* name = device != nullptr ? device->displayName : "?";
  const char* command =
      step.command == studio::CommandType::RecordTrigger
          ? "Shutter"
          : step.command == studio::CommandType::RecordStart
          ? "Rec"
          : (step.command == studio::CommandType::RecordStop
                 ? "Stop"
                 : (step.command == studio::CommandType::SetLightCct ||
                    step.command == studio::CommandType::SetLightCctAndOn
                        ? "Look + On"
                        : (step.command == studio::CommandType::SetLightRgb ||
                           step.command == studio::CommandType::SetLightRgbAndOn
                               ? "Look + On"
                               : (step.command == studio::CommandType::TurnOn
                                      ? "On"
                                      : (step.command == studio::CommandType::TurnOff
                                             ? "Off"
                                             : "Cmd")))));
  std::snprintf(buffer, capacity, "%s %s", command, name);
}

void ensureScreens();
void refreshList();
void refreshRun();
void refreshEdit();
void refreshEditDeferred(void*) {
  if (visible && view == View::Edit && editBody != nullptr) refreshEdit();
}
void showListView();
void showRunView(studio::SceneId sceneId);
void showEditView(studio::SceneId sceneId, bool startList);
void onCreationNameDone(const char* name);
void onCreationNameCancel();
void closeSettings();
void closeRecordingGuard();
void buildRecordingGuard();
void releaseHeldScene();

bool isSceneRecordingOrStarting() {
  const studio::SceneProgress& progress = studio::scenes().progress();
  if (progress.sceneId != currentScene) {
    return false;
  }
  return progress.phase == studio::ScenePhase::IdleArmed ||
         progress.phase == studio::ScenePhase::RunningStart ||
         (progress.phase == studio::ScenePhase::Connecting &&
          progress.runningStart);
}

bool cutConfirmActive() {
  return cutConfirmUntilMs != 0 &&
         static_cast<int32_t>(millis() - cutConfirmUntilMs) < 0;
}

void clearCutGuardState() {
  cutConfirmUntilMs = 0;
  stopHolding = false;
  stopHoldStartedMs = 0;
  stopHoldTriggered = false;
}

void clearArmAutoStart() {
  armAutoStart = false;
  armedAutoStartScene = studio::kInvalidSceneId;
}

bool targetFailedInStart(const studio::SceneRecord& record,
                         const studio::SceneProgress& progress,
                         studio::InstanceId instanceId) {
  if (progress.sceneId != record.sceneId || progress.failedStartStepMask == 0) {
    return false;
  }
  for (uint8_t i = 0; i < record.startCount; ++i) {
    const studio::SceneStep& step = record.startSteps[i];
    if (step.type == studio::SceneStepType::Action &&
        step.targetId == instanceId &&
        (progress.failedStartStepMask & (studio::SceneStepMask{1} << i)) != 0) {
      return true;
    }
  }
  return false;
}

bool targetBlindStarted(const studio::SceneRecord& record,
                        const studio::SceneProgress& progress,
                        studio::InstanceId instanceId) {
  if (progress.sceneId != record.sceneId || progress.startedStepMask == 0) {
    return false;
  }
  for (uint8_t i = 0; i < record.startCount; ++i) {
    const studio::SceneStep& step = record.startSteps[i];
    if (step.type == studio::SceneStepType::Action &&
        step.targetId == instanceId &&
        studio::commandBlindToggle(step.command) &&
        (progress.startedStepMask & (studio::SceneStepMask{1} << i)) != 0) {
      return true;
    }
  }
  return false;
}

uint8_t collectTargets(const studio::SceneRecord& record,
                       studio::InstanceId (&targets)[CONFIG_MAX_ACTIVE_INSTANCES]) {
  uint8_t count = 0;
  const studio::SceneStep* lists[] = {record.startSteps, record.stopSteps};
  const uint8_t counts[] = {record.startCount, record.stopCount};
  for (size_t list = 0; list < 2; ++list) {
    for (uint8_t i = 0; i < counts[list]; ++i) {
      const studio::SceneStep& step = lists[list][i];
      if (step.type != studio::SceneStepType::Action) {
        continue;
      }
      bool known = false;
      for (uint8_t target = 0; target < count; ++target) {
        if (targets[target] == step.targetId) {
          known = true;
          break;
        }
      }
      if (!known && count < CONFIG_MAX_ACTIVE_INSTANCES) {
        targets[count++] = step.targetId;
      }
    }
  }
  return count;
}

bool allTargetsReady(const studio::SceneRecord& record) {
  studio::InstanceId targets[CONFIG_MAX_ACTIVE_INSTANCES] = {};
  const uint8_t count = collectTargets(record, targets);
  if (count == 0) {
    return false;
  }
  for (uint8_t i = 0; i < count; ++i) {
    const studio::DeviceRuntimeState runtime =
        studio::devices().runtimeState(targets[i]);
    if (runtime.link != studio::LinkState::Connected || !runtime.protocolReady) {
      return false;
    }
  }
  return true;
}

void onBackToHome(lv_event_t*) {
  haptic_feedback::request(haptic_feedback::Pattern::Back);
  hide();
  ui::showHome();
}

void onBackToList(lv_event_t*) {
  if (isSceneRecordingOrStarting()) {
    haptic_feedback::request(haptic_feedback::Pattern::Error);
    buildRecordingGuard();
    return;
  }
  if (studio::scenes().progress().phase == studio::ScenePhase::RunningStop) {
    return;
  }
  haptic_feedback::request(haptic_feedback::Pattern::Back);
  clearArmAutoStart();
  clearCutGuardState();
  // Keep held links warm across the Scenes list so switching to another scene
  // reuses shared BLE/Wi-Fi targets (ADR-020). Returning Home releases them.
  showListView();
}

void onCycleNextScene(lv_event_t*) {
  if (isSceneRecordingOrStarting() || studio::scenes().busy() ||
      studio::scenes().count() <= 1) {
    return;
  }
  const size_t total = studio::scenes().count();
  size_t currentIndex = total;
  for (size_t i = 0; i < total; ++i) {
    const studio::SceneRecord* rec = studio::scenes().at(i);
    if (rec != nullptr && rec->sceneId == currentScene) {
      currentIndex = i;
      break;
    }
  }
  for (size_t offset = 1; offset < total; ++offset) {
    const size_t idx = (currentIndex + offset) % total;
    const studio::SceneRecord* candidate = studio::scenes().at(idx);
    if (candidate != nullptr && candidate->enabled &&
        candidate->sceneId != currentScene) {
      showRunView(candidate->sceneId);
      return;
    }
  }
}

void onBackFromEdit(lv_event_t*) {
  haptic_feedback::request(haptic_feedback::Pattern::Back);
  if (creatingScene && !editingStart) {
    showEditView(currentScene, true);
    return;
  }
  if (creatingScene) {
    const studio::SceneId abandoned = currentScene;
    creatingScene = false;
    currentScene = studio::kInvalidSceneId;
    if (abandoned != studio::kInvalidSceneId) {
      studio::scenes().remove(abandoned);
    }
    showListView();
    return;
  }
  showRunView(currentScene);
}

void onOpenScene(lv_event_t* event) { showRunView(eventScene(event)); }

void onOpenDeviceControl(lv_event_t* event) {
  const studio::SceneProgress& progress = studio::scenes().progress();
  if (progress.phase == studio::ScenePhase::RunningStart ||
      progress.phase == studio::ScenePhase::RunningStop) {
    return;
  }
  const studio::InstanceId instanceId = eventInstance(event);
  const studio::SceneRecord* record = studio::scenes().find(currentScene);
  if (record != nullptr && progress.sceneId == currentScene &&
      progress.phase == studio::ScenePhase::Failed &&
      progress.failedStartStepMask != 0 &&
      targetFailedInStart(*record, progress, instanceId)) {
    studio::scenes().retryFailedStart();
    refreshRun();
    return;
  }
  const studio::DeviceRuntimeState runtime =
      studio::devices().runtimeState(instanceId);
  if (!studio::devices().isActive(instanceId) ||
      runtime.link == studio::LinkState::Disconnected) {
    if (progress.sceneId == currentScene &&
        progress.phase == studio::ScenePhase::IdleArmed) {
      if (!studio::devices().isActive(instanceId)) {
        studio::devices().acquire(instanceId, studio::ConnectionOwner::Sequence);
      } else {
        studio::DeviceCommand cmd;
        cmd.instanceId = instanceId;
        cmd.type = studio::CommandType::Connect;
        studio::devices().enqueue(cmd);
      }
    } else if (currentScene != studio::kInvalidSceneId) {
      studio::scenes().prepare(currentScene);
    }
    refreshRun();
    return;
  }
  borrowedDeviceOpen = true;
  ui::showDevice(instanceId);
}

void onCreationNameDone(const char* name) {
  if (currentScene == studio::kInvalidSceneId || name == nullptr ||
      name[0] == '\0' ||
      studio::scenes().rename(currentScene, name) !=
          studio::SceneRegistryStatus::Ok) {
    const studio::SceneRecord* record = studio::scenes().find(currentScene);
    if (record != nullptr) {
      ui::promptRename(record->name, onCreationNameDone,
                       onCreationNameCancel);
    }
    return;
  }
  creatingScene = false;
  showRunView(currentScene);
}

void onCreationNameCancel() {
  showEditView(currentScene, false);
}

void onAddBlank(lv_event_t*) {
  if (studio::scenes().busy()) {
    return;
  }
  if (studio::scenes().holdsLinks()) {
    releaseHeldScene();
  }
  char name[studio::kDeviceNameCapacity];
  std::snprintf(name, sizeof(name), "Sequence %u",
                static_cast<unsigned>(studio::scenes().count() + 1));
  studio::SceneId id = studio::kInvalidSceneId;
  if (studio::scenes().add(name, id) == studio::SceneRegistryStatus::Ok) {
    creatingScene = true;
    showEditView(id, true);
  }
}

void onCreationNext(lv_event_t*) {
  const studio::SceneRecord* record = studio::scenes().find(currentScene);
  if (!creatingScene || record == nullptr || record->startCount == 0) return;
  showEditView(currentScene, false);
}

void onCreationFinish(lv_event_t*) {
  const studio::SceneRecord* record = studio::scenes().find(currentScene);
  if (!creatingScene || record == nullptr || record->startCount == 0) return;
  ui::promptRename(record->name, onCreationNameDone, onCreationNameCancel);
}

void onCreationAdvance(lv_event_t* event) {
  if (editingStart) {
    onCreationNext(event);
  } else {
    onCreationFinish(event);
  }
}

bool canRetryFailedStart(const studio::SceneProgress& progress) {
  return progress.sceneId == currentScene &&
         progress.phase == studio::ScenePhase::Failed &&
         progress.failedStartStepMask != 0;
}

bool canArmWhileConnecting(const studio::SceneRecord& record,
                           const studio::SceneProgress& progress) {
  return progress.sceneId == currentScene &&
         progress.phase == studio::ScenePhase::Connecting &&
         !progress.runningStart && record.startCount > 0;
}

void onStart(lv_event_t*) {
  if (currentScene == studio::kInvalidSceneId) {
    return;
  }
  const studio::SceneRecord* record = studio::scenes().find(currentScene);
  const studio::SceneProgress& progress = studio::scenes().progress();
  if (canRetryFailedStart(progress)) {
    clearArmAutoStart();
    clearCutGuardState();
    studio::scenes().retryFailedStart();
    refreshRun();
    return;
  }
  if (record != nullptr && canArmWhileConnecting(*record, progress)) {
    if (armAutoStart && armedAutoStartScene == currentScene) {
      clearArmAutoStart();
    } else {
      armAutoStart = true;
      armedAutoStartScene = currentScene;
    }
    refreshRun();
    return;
  }
  clearArmAutoStart();
  clearCutGuardState();
  studio::scenes().start(currentScene);
  refreshRun();
}

void executeStopNow() {
  clearArmAutoStart();
  clearCutGuardState();
  studio::scenes().stop();
  refreshRun();
}

void onStop(lv_event_t*) {
  if (stopHoldTriggered) {
    stopHoldTriggered = false;
    return;
  }
  const studio::SceneProgress& progress = studio::scenes().progress();
  const bool guardedCut =
      studio::panelSettings().get().cutGuard &&
      progress.sceneId == currentScene &&
      progress.phase == studio::ScenePhase::IdleArmed;
  if (guardedCut) {
    if (cutConfirmActive()) {
      executeStopNow();
    } else {
      cutConfirmUntilMs = millis() + kCutConfirmWindowMs;
      haptic_feedback::request(haptic_feedback::Pattern::Press);
      refreshRun();
    }
    return;
  }
  executeStopNow();
}

void onStopPressed(lv_event_t*) {
  const studio::SceneProgress& progress = studio::scenes().progress();
  if (!studio::panelSettings().get().cutGuard ||
      progress.sceneId != currentScene ||
      progress.phase != studio::ScenePhase::IdleArmed) {
    return;
  }
  stopHolding = true;
  stopHoldTriggered = false;
  stopHoldStartedMs = millis();
}

void onStopReleased(lv_event_t*) {
  stopHolding = false;
}

bool canStartSequence(const studio::SceneRecord& record,
                      const studio::SceneProgress& progress) {
  const bool forScene = progress.sceneId == currentScene;
  if (canRetryFailedStart(progress) || canArmWhileConnecting(record, progress)) {
    return true;
  }
  const bool ready = forScene && progress.phase == studio::ScenePhase::Ready;
  return !studio::scenes().busy() && allTargetsReady(record) &&
         record.startCount > 0 &&
         (ready || progress.phase == studio::ScenePhase::Idle ||
          progress.phase == studio::ScenePhase::Completed ||
          (forScene && progress.phase == studio::ScenePhase::Failed) ||
          !forScene);
}

bool canStopSequence(const studio::SceneRecord&,
                     const studio::SceneProgress& progress) {
  if (progress.sceneId != currentScene) {
    return false;
  }
  // Never disable Stop during IdleArmed or post-Start Failed even if one or
  // more targets dropped; surviving rolling devices must always remain
  // stoppable.
  const bool armedOrFailed =
      progress.phase == studio::ScenePhase::IdleArmed ||
      (progress.phase == studio::ScenePhase::Failed &&
       progress.lastStatus != studio::SceneRunStatus::ConnectTimeout);
  return armedOrFailed || progress.phase == studio::ScenePhase::RunningStart ||
         (progress.phase == studio::ScenePhase::Connecting &&
          progress.runningStart);
}

bool sequenceHoldsOrBusy() {
  const studio::SceneProgress& progress = studio::scenes().progress();
  if (progress.sceneId != currentScene) {
    return false;
  }
  return studio::scenes().holdsLinks() || studio::scenes().busy() ||
         progress.phase == studio::ScenePhase::Ready ||
         progress.phase == studio::ScenePhase::IdleArmed ||
         progress.phase == studio::ScenePhase::Failed;
}

void onPrepareOrCancel(lv_event_t*) {
  if (currentScene == studio::kInvalidSceneId) {
    return;
  }
  if (isSceneRecordingOrStarting()) {
    return;
  }
  clearArmAutoStart();
  clearCutGuardState();
  if (sequenceHoldsOrBusy()) {
    studio::scenes().cancel();
  } else {
    studio::scenes().prepare(currentScene);
  }
  refreshRun();
}

void closeRecordingGuard() {
  if (recordingGuardOverlay != nullptr) {
    lv_obj_del(recordingGuardOverlay);
    recordingGuardOverlay = nullptr;
  }
}

void onGuardStopAll(lv_event_t*) {
  closeRecordingGuard();
  executeStopNow();
}

void onGuardLeave(lv_event_t*) {
  closeRecordingGuard();
  clearArmAutoStart();
  clearCutGuardState();
  studio::scenes().cancel();
  showListView();
}

void onGuardCancel(lv_event_t*) {
  closeRecordingGuard();
}

void buildRecordingGuard() {
  closeRecordingGuard();
  recordingGuardOverlay = lv_obj_create(lv_layer_top());
  lv_obj_set_size(recordingGuardOverlay, 238, 238);
  lv_obj_center(recordingGuardOverlay);
  lv_obj_set_style_radius(recordingGuardOverlay, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(recordingGuardOverlay, lv_color_hex(kColBg), 0);
  lv_obj_set_style_border_color(recordingGuardOverlay,
                                lv_color_hex(kColTallyRed), 0);
  lv_obj_set_style_border_width(recordingGuardOverlay, 3, 0);
  lv_obj_set_style_pad_all(recordingGuardOverlay, 0, 0);
  lv_obj_clear_flag(recordingGuardOverlay, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t* title = lv_label_create(recordingGuardOverlay);
  lv_obj_set_width(title, 180);
  lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(title, UI_FONT_16, 0);
  lv_obj_set_style_text_color(title, lv_color_hex(kColTallyRed), 0);
  lv_label_set_text(title, "STILL RECORDING");
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 38);

  lv_obj_t* detail = lv_label_create(recordingGuardOverlay);
  lv_obj_set_width(detail, 174);
  lv_label_set_long_mode(detail, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(detail, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(detail, UI_FONT_12, 0);
  lv_obj_set_style_text_color(detail, lv_color_hex(kColMuted), 0);
  lv_label_set_text(detail, "Stop all devices before\nleaving this sequence?");
  lv_obj_align(detail, LV_ALIGN_TOP_MID, 0, 68);

  lv_obj_t* stopAll =
      makeButton(recordingGuardOverlay, "Stop all", onGuardStopAll, kColTallyRed);
  lv_obj_set_size(stopAll, 138, 32);
  lv_obj_align(stopAll, LV_ALIGN_TOP_MID, 0, 108);

  lv_obj_t* leave =
      makeButton(recordingGuardOverlay, "Leave", onGuardLeave, kColPanel);
  lv_obj_set_size(leave, 138, 30);
  lv_obj_align(leave, LV_ALIGN_TOP_MID, 0, 146);

  lv_obj_t* keepRolling =
      makeButton(recordingGuardOverlay, "Keep rolling", onGuardCancel, kColBg);
  lv_obj_set_size(keepRolling, 118, 26);
  lv_obj_set_style_border_color(keepRolling, lv_color_hex(kColMuted), 0);
  lv_obj_set_style_border_width(keepRolling, 1, 0);
  lv_obj_set_style_text_font(lv_obj_get_child(keepRolling, 0), UI_FONT_12, 0);
  lv_obj_align(keepRolling, LV_ALIGN_BOTTOM_MID, 0, -24);
}

bool canMutateScene() {
  if (studio::scenes().busy()) {
    return false;
  }
  const studio::SceneProgress& progress = studio::scenes().progress();
  if (progress.sceneId == currentScene &&
      progress.phase == studio::ScenePhase::IdleArmed) {
    return false;
  }
  return true;
}

bool canDeleteScene() {
  const studio::SceneProgress& progress = studio::scenes().progress();
  if (progress.sceneId != currentScene) {
    return true;
  }
  return progress.phase != studio::ScenePhase::RunningStart &&
         progress.phase != studio::ScenePhase::RunningStop &&
         progress.phase != studio::ScenePhase::IdleArmed &&
         !(progress.phase == studio::ScenePhase::Connecting &&
           progress.runningStart);
}

void refreshSettingsBody();

void onEditStart(lv_event_t*) {
  if (!canMutateScene()) {
    return;
  }
  closeSettings();
  creatingScene = false;
  // Keep prepared links held while editing steps.
  showEditView(currentScene, true);
}

void onEditStop(lv_event_t*) {
  if (!canMutateScene()) {
    return;
  }
  closeSettings();
  creatingScene = false;
  showEditView(currentScene, false);
}

void onCustomizeStop(lv_event_t*) {
  if (studio::scenes().customizeStop(currentScene) ==
      studio::SceneRegistryStatus::Ok) {
    confirmUseGenerated = false;
    lv_async_call(refreshEditDeferred, nullptr);
  }
}

void onUseGeneratedStop(lv_event_t*) {
  if (!confirmUseGenerated) {
    confirmUseGenerated = true;
    lv_async_call(refreshEditDeferred, nullptr);
    return;
  }
  if (studio::scenes().useGeneratedStop(currentScene) ==
      studio::SceneRegistryStatus::Ok) {
    confirmUseGenerated = false;
    lv_async_call(refreshEditDeferred, nullptr);
  }
}

void onDeleteScene(lv_event_t*) {
  if (!canDeleteScene()) {
    return;
  }
  if (!deleteSceneArmed) {
    deleteSceneArmed = true;
    refreshSettingsBody();
    return;
  }
  closeSettings();
  const studio::SceneProgress& progress = studio::scenes().progress();
  if (studio::scenes().holdsLinks() || progress.sceneId == currentScene) {
    studio::scenes().cancel();
  }
  if (studio::scenes().remove(currentScene) !=
      studio::SceneRegistryStatus::Ok) {
    return;
  }
  currentScene = studio::kInvalidSceneId;
  showListView();
}

void onSceneRenameDone(const char* name) {
  if (currentScene != studio::kInvalidSceneId && name != nullptr) {
    studio::scenes().rename(currentScene, name);
  }
  refreshRun();
}

void onRenameScene(lv_event_t*) {
  if (!canMutateScene()) {
    return;
  }
  const studio::SceneRecord* record = studio::scenes().find(currentScene);
  if (record == nullptr) {
    return;
  }
  closeSettings();
  ui::promptRename(record->name, onSceneRenameDone);
}

void onDuplicateScene(lv_event_t*) {
  if (!canMutateScene()) {
    return;
  }
  studio::SceneId copyId = studio::kInvalidSceneId;
  if (studio::scenes().duplicate(currentScene, copyId) !=
      studio::SceneRegistryStatus::Ok) {
    return;
  }
  closeSettings();
  currentScene = copyId;
  refreshRun();
}

void closeSettings() {
  if (settingsOverlay != nullptr) {
    lv_obj_del(settingsOverlay);
    settingsOverlay = nullptr;
  }
  settingsTitle = nullptr;
  settingsBody = nullptr;
  deleteSceneArmed = false;
}

void onCloseSettings(lv_event_t*) { closeSettings(); }

void onCancelDeleteScene(lv_event_t*) {
  deleteSceneArmed = false;
  refreshSettingsBody();
}

void buildSettingsOverlay() {
  closeSettings();
  settingsOverlay = lv_obj_create(lv_layer_top());
  lv_obj_set_size(settingsOverlay, 240, 240);
  lv_obj_center(settingsOverlay);
  lv_obj_set_style_radius(settingsOverlay, 120, 0);
  lv_obj_set_style_bg_color(settingsOverlay, lv_color_hex(kColBg), 0);
  lv_obj_set_style_border_width(settingsOverlay, 0, 0);
  lv_obj_set_style_pad_all(settingsOverlay, 0, 0);
  lv_obj_clear_flag(settingsOverlay, LV_OBJ_FLAG_SCROLLABLE);

  const studio::SceneRecord* record = studio::scenes().find(currentScene);
  studio_ui::RoundPageHeaderOptions header;
  header.title = record != nullptr ? record->name : "Sequence";
  header.backSymbol = LV_SYMBOL_CLOSE;
  header.onBack = onCloseSettings;
  header.panelColor = kColPanel;
  header.textColor = kColText;
  settingsTitle =
      studio_ui::createRoundPageHeader(settingsOverlay, header).title;

  settingsBody = studio_ui::createRoundPageMenuBody(settingsOverlay);
  refreshSettingsBody();
}

void refreshSettingsBody() {
  if (settingsBody == nullptr || settingsTitle == nullptr) return;
  lv_obj_clean(settingsBody);

  const studio::SceneRecord* record = studio::scenes().find(currentScene);
  if (deleteSceneArmed) {
    lv_label_set_text(settingsTitle, "Delete?");
    lv_obj_t* warning = lv_label_create(settingsBody);
    lv_obj_set_width(warning, lv_pct(100));
    lv_label_set_long_mode(warning, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(warning, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(warning, UI_FONT_14, 0);
    lv_obj_set_style_text_color(warning, lv_color_hex(kColMuted), 0);
    char message[studio::kDeviceNameCapacity + 40];
    std::snprintf(message, sizeof(message), "Delete %s?\nThis cannot be undone.",
                  record != nullptr ? record->name : "this sequence");
    lv_label_set_text(warning, message);
    lv_obj_t* cancel =
        makeButton(settingsBody, "Cancel", onCancelDeleteScene);
    lv_obj_set_size(cancel, lv_pct(100), 32);
    lv_obj_t* confirm =
        makeButton(settingsBody, "Delete sequence", onDeleteScene, kColDanger);
    lv_obj_set_size(confirm, lv_pct(100), 32);
    return;
  }

  lv_label_set_text(settingsTitle, record != nullptr ? record->name : "Sequence");

  lv_obj_t* rename = makeButton(settingsBody, "Rename", onRenameScene);
  lv_obj_set_size(rename, lv_pct(100), 32);
  lv_obj_t* editStart = makeButton(settingsBody, "Edit Start", onEditStart);
  lv_obj_set_size(editStart, lv_pct(100), 32);
  lv_obj_t* editStop = makeButton(settingsBody, "Edit Stop", onEditStop);
  lv_obj_set_size(editStop, lv_pct(100), 32);
  lv_obj_t* duplicate =
      makeButton(settingsBody, "Duplicate", onDuplicateScene);
  lv_obj_set_size(duplicate, lv_pct(100), 32);
  lv_obj_t* del = makeButton(settingsBody, "Delete", onDeleteScene, kColDanger);
  lv_obj_set_size(del, lv_pct(100), 32);
  if (!canDeleteScene()) {
    lv_obj_add_state(del, LV_STATE_DISABLED);
  }
}

void onOpenSettings(lv_event_t*) {
  if (ui::renamePromptActive() || recordingGuardOverlay != nullptr) {
    return;
  }
  const studio::SceneProgress& progress = studio::scenes().progress();
  // Keep Ready/Completed/Armed links warm when opening Settings. Only cancel
  // an in-progress idle Connecting attempt (without runningStart) so opening
  // Settings during initial prep stops scanning/connecting cleanly.
  if (progress.sceneId == currentScene &&
      progress.phase == studio::ScenePhase::Connecting &&
      !progress.runningStart) {
    clearArmAutoStart();
    studio::scenes().cancel();
    refreshRun();
  }
  buildSettingsOverlay();
}

void releaseHeldScene() {
  const studio::SceneProgress& progress = studio::scenes().progress();
  if (progress.phase == studio::ScenePhase::RunningStop ||
      isSceneRecordingOrStarting()) {
    return;
  }
  clearArmAutoStart();
  clearCutGuardState();
  if (studio::scenes().holdsLinks() ||
      progress.sceneId != studio::kInvalidSceneId) {
    studio::scenes().cancel();
  }
}

bool loadEditable(studio::SceneRecord& record) {
  const studio::SceneRecord* source = studio::scenes().find(currentScene);
  if (source == nullptr) {
    return false;
  }
  record = *source;
  return true;
}

void closeAddOverlay() {
  if (picker_shell::active()) {
    picker_shell::hide();
  }
}

void saveSceneStep(const studio::SceneStep& step) {
  studio::SceneRecord record;
  if (!loadEditable(record)) {
    return;
  }
  studio::SceneStep* steps = editingStart ? record.startSteps : record.stopSteps;
  uint8_t& count = editingStart ? record.startCount : record.stopCount;
  if (editingStepIndex == kNoStepIndex) {
    if (count >= CONFIG_MAX_SCENE_STEPS) {
      return;
    }
    steps[count++] = step;
  } else {
    if (editingStepIndex >= count) {
      return;
    }
    steps[editingStepIndex] = step;
  }
  studio::scenes().replace(record);
  refreshEdit();
}

void onSceneWaitChosen(uint32_t waitMs) {
  saveSceneStep(studio::makeWaitStep(waitMs));
}

void onSceneActionChosen(studio::InstanceId instanceId,
                         studio::CommandType command, int32_t value0,
                         int32_t value1, int32_t value2) {
  saveSceneStep(studio::makeActionStep(instanceId, command, value0, value1,
                                       value2));
}

void onScenePickerClosed() { editingStepIndex = kNoStepIndex; }

picker_shell::Callbacks scenePickerCallbacks() {
  picker_shell::Callbacks callbacks;
  callbacks.onSceneAction = onSceneActionChosen;
  callbacks.onWaitChosen = onSceneWaitChosen;
  callbacks.onClosed = onScenePickerClosed;
  return callbacks;
}

void onOpenAddStep(lv_event_t*) {
  editingStepIndex = kNoStepIndex;
  picker_shell::show(picker_shell::Mode::SceneStep, scenePickerCallbacks());
}

void onEditStep(lv_event_t* event) {
  const uint8_t index = static_cast<uint8_t>(
      reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
  const studio::SceneRecord* record = studio::scenes().find(currentScene);
  if (record == nullptr) {
    return;
  }
  const studio::SceneStep* steps =
      editingStart ? record->startSteps : record->stopSteps;
  const uint8_t count = editingStart ? record->startCount : record->stopCount;
  if (index >= count) {
    return;
  }
  editingStepIndex = index;
  picker_shell::showSceneStep(steps[index], scenePickerCallbacks());
}

void onMoveUp(lv_event_t* event) {
  const uint8_t index = static_cast<uint8_t>(
      reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
  studio::SceneRecord record;
  if (!loadEditable(record) || index == 0) {
    return;
  }
  studio::SceneStep* steps = editingStart ? record.startSteps : record.stopSteps;
  const studio::SceneStep tmp = steps[index - 1];
  steps[index - 1] = steps[index];
  steps[index] = tmp;
  studio::scenes().replace(record);
  refreshEdit();
}

void onMoveDown(lv_event_t* event) {
  const uint8_t index = static_cast<uint8_t>(
      reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
  studio::SceneRecord record;
  if (!loadEditable(record)) {
    return;
  }
  uint8_t& count = editingStart ? record.startCount : record.stopCount;
  if (index + 1 >= count) {
    return;
  }
  studio::SceneStep* steps = editingStart ? record.startSteps : record.stopSteps;
  const studio::SceneStep tmp = steps[index + 1];
  steps[index + 1] = steps[index];
  steps[index] = tmp;
  studio::scenes().replace(record);
  refreshEdit();
}

void onDeleteStep(lv_event_t* event) {
  const uint8_t index = static_cast<uint8_t>(
      reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
  if (studio::scenes().removeStep(currentScene, editingStart, index) ==
      studio::SceneRegistryStatus::Ok) {
    // The trash button belongs to editBody. Let LVGL finish dispatching this
    // click before rebuilding the tree that owns the event target.
    lv_async_call(refreshEditDeferred, nullptr);
  }
}

void refreshList() {
  lv_obj_clean(listBody);
  if (studio::scenes().count() == 0) {
    lv_obj_t* empty = lv_label_create(listBody);
    lv_label_set_text(empty, "No sequences");
    lv_obj_set_style_text_font(empty, UI_FONT_14, 0);
    lv_obj_set_style_text_color(empty, lv_color_hex(kColMuted), 0);
  }
  for (size_t i = 0; i < studio::scenes().count(); ++i) {
    const studio::SceneRecord* record = studio::scenes().at(i);
    if (record == nullptr) {
      continue;
    }
    void* userData =
        reinterpret_cast<void*>(static_cast<uintptr_t>(record->sceneId));
    lv_obj_t* row = makeButton(listBody, record->name, onOpenScene, kColPanel);
    lv_obj_set_size(row, lv_pct(100), 34);
    lv_obj_remove_event_cb(row, onOpenScene);
    lv_obj_add_event_cb(row, onOpenScene, LV_EVENT_CLICKED, userData);
  }
}

void applyTallyRing(TallyMode mode) {
  if (tallyRing == nullptr || mode == activeTallyMode) {
    return;
  }
  lv_anim_del(tallyRing, setChipBorderOpacity);
  activeTallyMode = mode;
  if (mode == TallyMode::Off) {
    lv_obj_add_flag(tallyRing, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_obj_clear_flag(tallyRing, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_style_border_opa(tallyRing, LV_OPA_COVER, 0);
  if (mode == TallyMode::ConfirmedRed) {
    lv_obj_set_style_border_color(tallyRing, lv_color_hex(kColTallyRed), 0);
  } else if (mode == TallyMode::Amber) {
    lv_obj_set_style_border_color(tallyRing, lv_color_hex(kColWarn), 0);
  } else {
    lv_obj_set_style_border_color(tallyRing, lv_color_hex(kColTallyAlert), 0);
    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_var(&animation, tallyRing);
    lv_anim_set_exec_cb(&animation, setChipBorderOpacity);
    lv_anim_set_values(&animation, LV_OPA_20, LV_OPA_COVER);
    lv_anim_set_time(&animation, 350);
    lv_anim_set_playback_time(&animation, 350);
    lv_anim_set_repeat_count(&animation, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_path_cb(&animation, lv_anim_path_ease_in_out);
    lv_anim_start(&animation);
  }
}

void refreshRun() {
  const studio::SceneRecord* record = studio::scenes().find(currentScene);
  if (record == nullptr) {
    studio_ui::setLabelTextIfChanged(runTitle, "Missing");
    applyTallyRing(TallyMode::Off);
    return;
  }
  studio_ui::setLabelTextIfChanged(runTitle, record->name);

  if (cutConfirmUntilMs != 0 && !cutConfirmActive()) {
    cutConfirmUntilMs = 0;
  }

  const studio::SceneProgress& progress = studio::scenes().progress();
  const bool forScene = progress.sceneId == currentScene;
  const bool targetsReady = allTargetsReady(*record);

  // Arm-While-Connecting: trigger Start the instant Ready is reached.
  if (armAutoStart && armedAutoStartScene == currentScene) {
    if (!forScene || progress.phase == studio::ScenePhase::Failed ||
        progress.phase == studio::ScenePhase::Idle) {
      clearArmAutoStart();
    } else if (progress.phase == studio::ScenePhase::Ready && targetsReady) {
      clearArmAutoStart();
      studio::scenes().start(currentScene);
      refreshRun();
      return;
    }
  }

  const bool stablePhase = progress.phase == studio::ScenePhase::Ready ||
                           progress.phase == studio::ScenePhase::IdleArmed ||
                           progress.phase == studio::ScenePhase::Completed;
  const bool connectionFailed =
      forScene && progress.phase == studio::ScenePhase::Failed &&
      progress.lastStatus == studio::SceneRunStatus::ConnectTimeout;

  // Format primary phase / elapsed MM:SS timer line.
  char phaseBuf[40] = "Idle";
  uint32_t phaseCol = kColMuted;
  if (forScene) {
    if (progress.phase == studio::ScenePhase::IdleArmed) {
      const uint32_t elapsedSec =
          progress.armedSinceMs != 0
              ? static_cast<uint32_t>(millis() - progress.armedSinceMs) / 1000U
              : 0U;
      const uint32_t mins = elapsedSec / 60U;
      const uint32_t secs = elapsedSec % 60U;
      const char* tag =
          (progress.degraded && progress.droppedCount > 0)
              ? "DROP"
              : (progress.confirmedRecordingCount > 0
                     ? "REC"
                     : (progress.unconfirmedTriggerCount > 0 ? "TRIG"
                                                             : "LIVE"));
      std::snprintf(phaseBuf, sizeof(phaseBuf), "%s %02lu:%02lu", tag,
                    static_cast<unsigned long>(mins),
                    static_cast<unsigned long>(secs));
      phaseCol = (progress.degraded && progress.droppedCount > 0)
                     ? kColTallyAlert
                     : (progress.confirmedRecordingCount > 0
                            ? kColTallyRed
                            : (progress.unconfirmedTriggerCount > 0 ||
                                       progress.degraded
                                   ? kColWarn
                                   : kColOk));
    } else if (progress.phase == studio::ScenePhase::RunningStart ||
               progress.phase == studio::ScenePhase::RunningStop) {
      const char* verb =
          progress.phase == studio::ScenePhase::RunningStart ? "Starting"
                                                             : "Stopping";
      if (progress.stepCount > 0) {
        const uint8_t shownStep =
            progress.stepIndex < progress.stepCount
                ? static_cast<uint8_t>(progress.stepIndex + 1)
                : progress.stepCount;
        std::snprintf(phaseBuf, sizeof(phaseBuf), "%s %u/%u", verb,
                      static_cast<unsigned>(shownStep),
                      static_cast<unsigned>(progress.stepCount));
      } else {
        std::strncpy(phaseBuf, verb, sizeof(phaseBuf) - 1);
      }
      phaseCol = kColAccent;
    } else if (connectionFailed) {
      std::strncpy(phaseBuf, "Failed to connect", sizeof(phaseBuf) - 1);
      phaseCol = kColDanger;
    } else if (progress.phase == studio::ScenePhase::Connecting &&
               armAutoStart && armedAutoStartScene == currentScene) {
      std::strncpy(phaseBuf, "Armed (Connecting)", sizeof(phaseBuf) - 1);
      phaseCol = kColWarn;
    } else if (stablePhase && !targetsReady) {
      std::strncpy(phaseBuf, "Not connected", sizeof(phaseBuf) - 1);
      phaseCol = kColDanger;
    } else {
      std::strncpy(phaseBuf, phaseText(progress.phase), sizeof(phaseBuf) - 1);
      phaseCol = phaseColor(progress.phase, targetsReady);
    }
  }
  phaseBuf[sizeof(phaseBuf) - 1] = '\0';
  studio_ui::setLabelTextIfChanged(runPhase, phaseBuf);
  lv_obj_set_style_text_color(runPhase, lv_color_hex(phaseCol), 0);

  // Format secondary detail line (cut-guard prompt, degradedDetail, progress.detail).
  const char* detailText = "";
  uint32_t detailCol = kColMuted;
  if (cutConfirmActive()) {
    detailText = "Tap Stop again to Cut";
    detailCol = kColWarn;
  } else if (forScene && progress.degradedDetail[0] != '\0') {
    detailText = progress.degradedDetail;
    detailCol = progress.droppedCount > 0 ? kColTallyAlert : kColWarn;
  } else if (forScene && progress.detail[0] != '\0' &&
             std::strcmp(progress.detail, phaseBuf) != 0) {
    detailText = progress.detail;
    detailCol = progress.phase == studio::ScenePhase::Failed ? kColDanger
                                                             : kColMuted;
  }
  studio_ui::setLabelTextIfChanged(runDetail, detailText);
  lv_obj_set_style_text_color(runDetail, lv_color_hex(detailCol), 0);

  // Perimeter tally ring state.
  TallyMode nextTally = TallyMode::Off;
  if (forScene) {
    if (progress.phase == studio::ScenePhase::IdleArmed) {
      if (progress.degraded && progress.droppedCount > 0) {
        nextTally = TallyMode::AlertPulse;
      } else if (progress.confirmedRecordingCount > 0 && !progress.degraded &&
                 progress.droppedCount == 0) {
        nextTally = TallyMode::ConfirmedRed;
      } else if (progress.unconfirmedTriggerCount > 0 || progress.degraded) {
        nextTally = TallyMode::Amber;
      }
    } else if (progress.phase == studio::ScenePhase::Failed &&
               (progress.startedStepMask != 0 ||
                progress.failedStartStepMask != 0 || progress.anyStopFailed)) {
      nextTally = TallyMode::AlertPulse;
    } else if (progress.phase == studio::ScenePhase::Completed &&
               progress.anyStopFailed) {
      nextTally = TallyMode::Amber;
    }
  }
  applyTallyRing(nextTally);

  studio::InstanceId targetIds[CONFIG_MAX_ACTIVE_INSTANCES] = {};
  const uint8_t targetCount = collectTargets(*record, targetIds);
  bool rebuildChips = targetCount != runChipCount;
  for (uint8_t i = 0; !rebuildChips && i < targetCount; ++i) {
    rebuildChips = runChips[i].instanceId != targetIds[i];
  }
  if (rebuildChips) {
    for (uint8_t i = 0; i < runChipCount; ++i) {
      stopChipAnimation(runChips[i]);
    }
    lv_obj_clean(runChipRow);
    runChipCount = targetCount;

    const bool compactGrid = targetCount > 4;
    if (compactGrid) {
      lv_obj_set_size(runChipRow, 180, 72);
      lv_obj_align(runChipRow, LV_ALIGN_TOP_MID, 0, 55);
      if (targetCount > 8) {
        lv_obj_add_flag(runChipRow, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(runChipRow, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(runChipRow, LV_SCROLLBAR_MODE_OFF);
      } else {
        lv_obj_clear_flag(runChipRow, LV_OBJ_FLAG_SCROLLABLE);
      }
    } else {
      lv_obj_set_size(runChipRow, 184, 59);
      lv_obj_align(runChipRow, LV_ALIGN_TOP_MID, 0, 58);
      lv_obj_clear_flag(runChipRow, LV_OBJ_FLAG_SCROLLABLE);
    }

    const lv_coord_t slotWidth =
        compactGrid
            ? 45
            : (targetCount > 0 ? static_cast<lv_coord_t>(184 / targetCount)
                               : 184);
    const lv_coord_t slotHeight = compactGrid ? 36 : 59;
    const lv_coord_t circleSize = compactGrid ? 22 : 40;
    const uint16_t iconZoom = compactGrid ? 104 : 176;
    const lv_coord_t nameHeight = compactGrid ? 14 : 17;
    const lv_font_t* nameFont = compactGrid ? UI_FONT_12 : UI_FONT_14;

    for (uint8_t i = 0; i < targetCount; ++i) {
      RunChip& chip = runChips[i];
      chip = RunChip{};
      chip.instanceId = targetIds[i];
      const studio::DeviceRecord* device = studio::devices().find(targetIds[i]);
      const studio::InstanceProfile profile =
          device != nullptr ? studio::devices().profile(device->instanceId)
                            : studio::InstanceProfile{};

      const uint8_t col = compactGrid ? static_cast<uint8_t>(i % 4) : i;
      const uint8_t row = compactGrid ? static_cast<uint8_t>(i / 4) : 0;

      lv_obj_t* item = lv_obj_create(runChipRow);
      lv_obj_set_size(item, slotWidth, slotHeight);
      lv_obj_set_pos(item, static_cast<lv_coord_t>(col * slotWidth),
                     static_cast<lv_coord_t>(row * slotHeight));
      lv_obj_set_style_bg_opa(item, LV_OPA_TRANSP, 0);
      lv_obj_set_style_border_width(item, 0, 0);
      lv_obj_set_style_pad_all(item, 0, 0);
      lv_obj_clear_flag(item, LV_OBJ_FLAG_SCROLLABLE);

      void* userData = reinterpret_cast<void*>(
          static_cast<uintptr_t>(chip.instanceId));
      if (compactGrid) {
        // Give compact 4x2 chips the full 45x36 cell as a touch target.
        lv_obj_add_flag(item, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(item, onOpenDeviceControl, LV_EVENT_CLICKED,
                            userData);
      }

      chip.button = lv_btn_create(item);
      lv_obj_set_size(chip.button, circleSize, circleSize);
      lv_obj_align(chip.button, LV_ALIGN_TOP_MID, 0, 0);
      lv_obj_set_style_radius(chip.button, LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_bg_color(chip.button, lv_color_hex(kColPanel), 0);
      lv_obj_set_style_shadow_width(chip.button, 0, 0);
      lv_obj_set_style_border_width(chip.button, 0, 0);
      lv_obj_set_style_pad_all(chip.button, 0, 0);
      lv_obj_add_event_cb(chip.button, onOpenDeviceControl, LV_EVENT_CLICKED,
                          userData);

      chip.icon = lv_img_create(chip.button);
      lv_img_set_src(chip.icon, categoryIcon(profile.type));
      lv_img_set_zoom(chip.icon, iconZoom);
      lv_obj_center(chip.icon);

      // Draw the status ring after the icon. A parent border is rendered
      // before its children, so square icon artwork can otherwise cover the
      // ring at the corners even though transparent camera/recorder art does
      // not expose the layering error.
      chip.ring = lv_obj_create(chip.button);
      lv_obj_set_size(chip.ring, circleSize, circleSize);
      lv_obj_center(chip.ring);
      lv_obj_set_style_radius(chip.ring, LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_bg_opa(chip.ring, LV_OPA_TRANSP, 0);
      lv_obj_set_style_border_width(chip.ring, 2, 0);
      lv_obj_set_style_pad_all(chip.ring, 0, 0);
      lv_obj_clear_flag(chip.ring, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_clear_flag(chip.ring, LV_OBJ_FLAG_SCROLLABLE);

      chip.recDot = lv_obj_create(item);
      lv_obj_set_size(chip.recDot, compactGrid ? 9 : 12, compactGrid ? 9 : 12);
      lv_obj_set_style_radius(chip.recDot, LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_bg_opa(chip.recDot, LV_OPA_COVER, 0);
      lv_obj_set_style_bg_color(chip.recDot, lv_color_hex(kColTallyRed), 0);
      lv_obj_set_style_border_width(chip.recDot, compactGrid ? 1 : 2, 0);
      lv_obj_set_style_border_color(chip.recDot, lv_color_hex(kColBg), 0);
      lv_obj_set_style_pad_all(chip.recDot, 0, 0);
      lv_obj_clear_flag(chip.recDot, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_clear_flag(chip.recDot, LV_OBJ_FLAG_SCROLLABLE);
      lv_obj_add_flag(chip.recDot, LV_OBJ_FLAG_HIDDEN);
      lv_obj_align_to(chip.recDot, chip.button, LV_ALIGN_TOP_RIGHT,
                      compactGrid ? 2 : 1, 0);

      lv_obj_t* name = lv_label_create(item);
      lv_label_set_text(name, device != nullptr ? device->displayName : "?");
      lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
      lv_obj_set_width(name, slotWidth - 2);
      lv_obj_set_height(name, nameHeight);
      lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
      lv_obj_set_style_text_font(name, nameFont, 0);
      lv_obj_set_style_text_color(name, lv_color_hex(kColMuted), 0);
      lv_obj_align(name, LV_ALIGN_BOTTOM_MID, 0, 0);
    }
    for (uint8_t i = targetCount; i < CONFIG_MAX_ACTIVE_INSTANCES; ++i) {
      runChips[i] = RunChip{};
    }
  }

  const bool chipNavigationDisabled =
      forScene && (progress.phase == studio::ScenePhase::RunningStart ||
                   progress.phase == studio::ScenePhase::RunningStop);
  for (uint8_t i = 0; i < runChipCount; ++i) {
    RunChip& chip = runChips[i];
    const studio::DeviceRuntimeState runtime =
        studio::devices().runtimeState(chip.instanceId);
    const bool stepFailed =
        forScene && targetFailedInStart(*record, progress, chip.instanceId);
    const bool blindStarted =
        forScene && targetBlindStarted(*record, progress, chip.instanceId);

    ChipState nextState = ChipState::Disconnected;
    if (runtime.pairingRejected || runtime.commandFailed || stepFailed) {
      nextState = ChipState::Failed;
    } else if (runtime.link == studio::LinkState::Connected &&
               runtime.protocolReady) {
      if (runtime.recording && runtime.recordingConfirmed) {
        nextState = ChipState::RecordingConfirmed;
      } else if (runtime.recording ||
                 (forScene && progress.phase == studio::ScenePhase::IdleArmed &&
                  blindStarted)) {
        nextState = ChipState::RecordingUnconfirmed;
      } else {
        nextState = ChipState::Ready;
      }
    } else if (connectionFailed) {
      nextState = ChipState::Failed;
    } else if (forScene && progress.phase == studio::ScenePhase::IdleArmed) {
      nextState = ChipState::Dropped;
    } else if ((forScene &&
                progress.phase == studio::ScenePhase::Connecting) ||
               runtime.link == studio::LinkState::Scanning ||
               runtime.link == studio::LinkState::Connecting ||
               runtime.link == studio::LinkState::Connected) {
      // Drivers report Disconnected during the central's bounded retry
      // backoff. The sequence phase preserves the operator-facing intent.
      nextState = ChipState::Connecting;
    }

    if (nextState != chip.state) {
      stopChipAnimation(chip);
      chip.state = nextState;
      lv_obj_set_style_border_opa(chip.ring, LV_OPA_COVER, 0);
      const bool thickRing = nextState == ChipState::Failed ||
                             nextState == ChipState::Dropped;
      lv_obj_set_style_border_width(chip.ring, thickRing ? 3 : 2, 0);
      if (chip.recDot != nullptr) {
        if (nextState == ChipState::RecordingConfirmed) {
          lv_obj_set_style_bg_color(chip.recDot, lv_color_hex(kColTallyRed), 0);
          lv_obj_clear_flag(chip.recDot, LV_OBJ_FLAG_HIDDEN);
        } else if (nextState == ChipState::RecordingUnconfirmed) {
          lv_obj_set_style_bg_color(chip.recDot, lv_color_hex(kColWarn), 0);
          lv_obj_clear_flag(chip.recDot, LV_OBJ_FLAG_HIDDEN);
        } else {
          lv_obj_add_flag(chip.recDot, LV_OBJ_FLAG_HIDDEN);
        }
      }
      if (nextState == ChipState::Ready ||
          nextState == ChipState::RecordingConfirmed ||
          nextState == ChipState::RecordingUnconfirmed) {
        lv_obj_set_style_border_color(chip.ring, lv_color_hex(kColOk), 0);
      } else if (nextState == ChipState::Failed ||
                 nextState == ChipState::Dropped) {
        lv_obj_set_style_border_color(chip.ring, lv_color_hex(kColTallyAlert),
                                      0);
        lv_anim_t animation;
        lv_anim_init(&animation);
        lv_anim_set_var(&animation, chip.ring);
        lv_anim_set_exec_cb(&animation, setChipBorderOpacity);
        lv_anim_set_values(&animation, LV_OPA_20, LV_OPA_COVER);
        lv_anim_set_time(&animation, 400);
        lv_anim_set_playback_time(&animation, 400);
        lv_anim_set_repeat_count(&animation, LV_ANIM_REPEAT_INFINITE);
        lv_anim_set_path_cb(&animation, lv_anim_path_ease_in_out);
        lv_anim_start(&animation);
      } else if (nextState == ChipState::Disconnected) {
        lv_obj_set_style_border_color(chip.ring, lv_color_hex(kColMuted), 0);
      } else {
        lv_obj_set_style_border_color(chip.ring,
                                      lv_color_hex(kColConnecting), 0);
        lv_anim_t animation;
        lv_anim_init(&animation);
        lv_anim_set_var(&animation, chip.ring);
        lv_anim_set_exec_cb(&animation, setChipBorderOpacity);
        lv_anim_set_values(&animation, LV_OPA_30, LV_OPA_COVER);
        lv_anim_set_time(&animation, 600);
        lv_anim_set_playback_time(&animation, 600);
        lv_anim_set_repeat_count(&animation, LV_ANIM_REPEAT_INFINITE);
        lv_anim_set_path_cb(&animation, lv_anim_path_ease_in_out);
        lv_anim_start(&animation);
      }
    }
    if (chipNavigationDisabled) {
      lv_obj_add_state(chip.button, LV_STATE_DISABLED);
      lv_obj_set_style_img_opa(chip.icon, LV_OPA_50, 0);
    } else {
      lv_obj_clear_state(chip.button, LV_STATE_DISABLED);
      lv_obj_set_style_img_opa(chip.icon, LV_OPA_COVER, 0);
    }
  }

  const bool busy = studio::scenes().busy();
  const bool canStart = canStartSequence(*record, progress);
  const bool retryMode = canRetryFailedStart(progress);
  const bool armMode = canArmWhileConnecting(*record, progress);
  const bool armedNow = armMode && armAutoStart &&
                        armedAutoStartScene == currentScene;
  studio_ui::setLabelTextIfChanged(
      lv_obj_get_child(startButton, 0),
      retryMode ? "Retry" : (armedNow ? "Armed" : (armMode ? "Arm" : "Start")));
  lv_obj_set_style_bg_color(
      startButton,
      lv_color_hex(retryMode || armedNow ? kColWarnAction
                                         : (armMode ? kColAccent : kColOk)),
      0);
  if (canStart) {
    lv_obj_clear_state(startButton, LV_STATE_DISABLED);
  } else {
    lv_obj_add_state(startButton, LV_STATE_DISABLED);
  }

  const bool canStop = canStopSequence(*record, progress);
  const bool cutArmed = cutConfirmActive();
  studio_ui::setLabelTextIfChanged(lv_obj_get_child(stopButton, 0),
                                   cutArmed ? "Cut?" : "Stop");
  lv_obj_set_style_bg_color(
      stopButton, lv_color_hex(cutArmed ? kColWarnAction : kColDanger), 0);
  if (canStop && progress.phase != studio::ScenePhase::RunningStop) {
    lv_obj_clear_state(stopButton, LV_STATE_DISABLED);
  } else {
    lv_obj_add_state(stopButton, LV_STATE_DISABLED);
  }

  if (prepareCancelButton != nullptr) {
    const bool hideDone =
        forScene && (progress.phase == studio::ScenePhase::IdleArmed ||
                     progress.phase == studio::ScenePhase::RunningStart ||
                     progress.phase == studio::ScenePhase::RunningStop);
    if (hideDone) {
      lv_obj_add_flag(prepareCancelButton, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_clear_flag(prepareCancelButton, LV_OBJ_FLAG_HIDDEN);
      const bool linkedOrBusy = sequenceHoldsOrBusy();
      const bool connecting =
          forScene && progress.phase == studio::ScenePhase::Connecting;
      const char* action = !linkedOrBusy ? "Prepare"
                                        : (connecting ? "Cancel" : "Done");
      studio_ui::setLabelTextIfChanged(lv_obj_get_child(prepareCancelButton, 0),
                                       action);
      lv_obj_set_style_bg_color(
          prepareCancelButton,
          lv_color_hex(linkedOrBusy ? kColPanel : kColAccent), 0);
      if (busy && progress.phase == studio::ScenePhase::RunningStop) {
        lv_obj_add_state(prepareCancelButton, LV_STATE_DISABLED);
      } else {
        lv_obj_clear_state(prepareCancelButton, LV_STATE_DISABLED);
      }
    }
  }
}

void refreshEdit() {
  const studio::SceneRecord* record = studio::scenes().find(currentScene);
  if (record == nullptr) {
    return;
  }
  const bool generatedStop = !editingStart &&
      record->stopMode == studio::SceneStopMode::Generated;
  lv_label_set_text(
      editTitle,
      creatingScene
          ? (editingStart ? "Start" : "Stop")
          : (editingStart ? "Start steps"
                          : (generatedStop ? "Generated Stop" : "Custom Stop")));
  if (creatingScene && editAdvanceButton == nullptr) {
    editAdvanceButton = studio_ui::createRoundPageHeaderButton(
        scrEdit, LV_SYMBOL_RIGHT, onCreationAdvance, kColAccent, kColText,
        true);
  } else if (!creatingScene && editAdvanceButton != nullptr) {
    lv_obj_del(editAdvanceButton);
    editAdvanceButton = nullptr;
  }
  if (editAdvanceButton != nullptr) {
    lv_label_set_text(lv_obj_get_child(editAdvanceButton, 0),
                      editingStart ? LV_SYMBOL_RIGHT : LV_SYMBOL_OK);
    lv_obj_set_style_bg_color(
        editAdvanceButton, lv_color_hex(editingStart ? kColAccent : kColOk),
        0);
    if (editingStart && record->startCount == 0) {
      lv_obj_add_state(editAdvanceButton, LV_STATE_DISABLED);
    } else {
      lv_obj_clear_state(editAdvanceButton, LV_STATE_DISABLED);
    }
  }
  lv_obj_clean(editBody);
  const studio::SceneStep* steps =
      editingStart ? record->startSteps : record->stopSteps;
  const uint8_t count = editingStart ? record->startCount : record->stopCount;
  if (count == 0) {
    lv_obj_t* empty = lv_label_create(editBody);
    lv_label_set_text(empty, generatedStop ? "No generated Stop actions"
                                           : "No steps");
    lv_obj_set_style_text_color(empty, lv_color_hex(kColMuted), 0);
    lv_obj_set_style_text_font(empty, UI_FONT_14, 0);
  }
  for (uint8_t i = 0; i < count; ++i) {
    char text[48];
    formatStep(text, sizeof(text), steps[i]);
    lv_obj_t* row = lv_obj_create(editBody);
    lv_obj_set_size(row, lv_pct(100), generatedStop ? 34 : 58);
    lv_obj_set_style_bg_color(row, lv_color_hex(kColPanel), 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(kColMuted), 0);
    lv_obj_set_style_border_opa(row, LV_OPA_60, 0);
    lv_obj_set_style_radius(row, 7, 0);
    lv_obj_set_style_pad_all(row, 2, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    void* userData = reinterpret_cast<void*>(static_cast<uintptr_t>(i));
    lv_obj_t* edit = generatedStop ? lv_label_create(row)
                                   : makeButton(row, text, onEditStep);
    if (generatedStop) {
      lv_label_set_text(edit, text);
      lv_obj_set_style_text_font(edit, UI_FONT_14, 0);
      lv_obj_set_style_text_color(edit, lv_color_hex(kColText), 0);
    }
    lv_obj_set_size(edit, generatedStop ? 170 : lv_pct(100), 24);
    lv_obj_align(edit, LV_ALIGN_TOP_MID, 0, 0);
    if (generatedStop) {
      lv_label_set_long_mode(edit, LV_LABEL_LONG_DOT);
      lv_obj_set_style_text_align(edit, LV_TEXT_ALIGN_LEFT, 0);
      continue;
    }
    lv_obj_set_style_border_width(edit, 0, 0);
    lv_obj_t* editLabel = lv_obj_get_child(edit, 0);
    lv_label_set_long_mode(editLabel, LV_LABEL_LONG_DOT);
    lv_obj_set_size(editLabel, 160, 18);
    lv_obj_set_style_text_align(editLabel, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_center(editLabel);
    lv_obj_remove_event_cb(edit, onEditStep);
    lv_obj_add_event_cb(edit, onEditStep, LV_EVENT_CLICKED, userData);

    lv_obj_t* up = makeButton(row, LV_SYMBOL_UP, onMoveUp);
    lv_obj_set_size(up, 28, 26);
    lv_obj_align(up, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_remove_event_cb(up, onMoveUp);
    lv_obj_add_event_cb(up, onMoveUp, LV_EVENT_CLICKED, userData);

    lv_obj_t* down = makeButton(row, LV_SYMBOL_DOWN, onMoveDown);
    lv_obj_set_size(down, 28, 26);
    lv_obj_align(down, LV_ALIGN_BOTTOM_LEFT, 30, 0);
    lv_obj_remove_event_cb(down, onMoveDown);
    lv_obj_add_event_cb(down, onMoveDown, LV_EVENT_CLICKED, userData);

    lv_obj_t* del = makeButton(row, LV_SYMBOL_TRASH, onDeleteStep, kColDanger);
    lv_obj_set_size(del, 28, 26);
    lv_obj_align(del, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    lv_obj_remove_event_cb(del, onDeleteStep);
    lv_obj_add_event_cb(del, onDeleteStep, LV_EVENT_CLICKED, userData);
  }
  lv_obj_t* addRow = lv_obj_create(editBody);
  lv_obj_set_size(addRow, lv_pct(100), count > 0 ? 34 : 28);
  lv_obj_set_style_bg_opa(addRow, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(addRow, 0, 0);
  lv_obj_set_style_pad_all(addRow, 0, 0);
  lv_obj_clear_flag(addRow, LV_OBJ_FLAG_SCROLLABLE);
  const char* actionText = generatedStop ? "Customize Stop" :
      (!editingStart && confirmUseGenerated ? "Discard custom?" :
       (!editingStart ? "Use generated" : "+ Add step"));
  lv_event_cb_t actionCallback = generatedStop ? onCustomizeStop :
      (!editingStart ? onUseGeneratedStop : onOpenAddStep);
  lv_obj_t* add = makeButton(addRow, actionText, actionCallback,
                             generatedStop ? kColAccent :
                             (!editingStart ? kColDanger : kColAccent));
  lv_obj_set_size(add, generatedStop ? 142 : 130, 28);
  lv_obj_align(add, LV_ALIGN_BOTTOM_MID, 0, 0);
}

void buildList() {
  scrList = lv_obj_create(nullptr);
  styleScreen(scrList);

  studio_ui::RoundPageHeaderOptions header;
  header.title = "Scenes";
  header.onBack = onBackToHome;
  header.panelColor = kColPanel;
  header.textColor = kColText;
  studio_ui::createRoundPageHeader(scrList, header);

  listBody = lv_obj_create(scrList);
  lv_obj_set_size(listBody, 188, 118);
  lv_obj_align(listBody, LV_ALIGN_TOP_MID, 0,
               studio_ui::kRoundPageContentY);
  lv_obj_set_style_bg_opa(listBody, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(listBody, 0, 0);
  lv_obj_set_style_pad_row(listBody, 4, 0);
  lv_obj_set_flex_flow(listBody, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_scroll_dir(listBody, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(listBody, LV_SCROLLBAR_MODE_OFF);

  lv_obj_t* add = makeButton(scrList, "+", onAddBlank, kColAccent);
  lv_obj_set_size(add, 48, 28);
  lv_obj_align(add, LV_ALIGN_BOTTOM_MID, 0, -26);
}

void buildRun() {
  scrRun = lv_obj_create(nullptr);
  styleScreen(scrRun);

  studio_ui::RoundPageHeaderOptions headerOptions;
  headerOptions.onBack = onBackToList;
  headerOptions.actionSymbol = LV_SYMBOL_SETTINGS;
  headerOptions.onAction = onOpenSettings;
  headerOptions.panelColor = kColPanel;
  headerOptions.textColor = kColText;
  const studio_ui::RoundPageHeader header =
      studio_ui::createRoundPageHeader(scrRun, headerOptions);
  runTitle = header.title;
  settingsButton = header.action;
  lv_obj_add_flag(runTitle, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(runTitle, onCycleNextScene, LV_EVENT_CLICKED, nullptr);

  runChipRow = lv_obj_create(scrRun);
  lv_obj_set_size(runChipRow, 184, 59);
  lv_obj_align(runChipRow, LV_ALIGN_TOP_MID, 0, 58);
  lv_obj_set_style_bg_opa(runChipRow, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(runChipRow, 0, 0);
  lv_obj_set_style_pad_all(runChipRow, 0, 0);
  lv_obj_clear_flag(runChipRow, LV_OBJ_FLAG_SCROLLABLE);

  startButton = makeButton(scrRun, "Start", onStart, kColOk);
  lv_obj_set_size(startButton, 72, 32);
  lv_obj_align(startButton, LV_ALIGN_TOP_MID, -41, 129);

  stopButton = makeButton(scrRun, "Stop", onStop, kColDanger);
  lv_obj_set_size(stopButton, 72, 32);
  lv_obj_align(stopButton, LV_ALIGN_TOP_MID, 41, 129);
  lv_obj_add_event_cb(stopButton, onStopPressed, LV_EVENT_PRESSED, nullptr);
  lv_obj_add_event_cb(stopButton, onStopReleased, LV_EVENT_RELEASED, nullptr);
  lv_obj_add_event_cb(stopButton, onStopReleased, LV_EVENT_PRESS_LOST, nullptr);

  runPhase = lv_label_create(scrRun);
  lv_obj_set_width(runPhase, 174);
  lv_label_set_long_mode(runPhase, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_font(runPhase, UI_FONT_14, 0);
  lv_obj_set_style_text_color(runPhase, lv_color_hex(kColMuted), 0);
  lv_obj_set_style_text_align(runPhase, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(runPhase, LV_ALIGN_TOP_MID, 0, 163);

  runDetail = lv_label_create(scrRun);
  studio_ui::configureTitleMarquee(runDetail, 158, UI_FONT_12);
  lv_obj_set_style_text_color(runDetail, lv_color_hex(kColMuted), 0);
  lv_label_set_text(runDetail, "");
  lv_obj_align(runDetail, LV_ALIGN_TOP_MID, 0, 180);

  prepareCancelButton =
      makeButton(scrRun, "Prepare", onPrepareOrCancel, kColAccent);
  lv_obj_set_size(prepareCancelButton, 86, 26);
  lv_obj_align(prepareCancelButton, LV_ALIGN_BOTTOM_MID, 0, -18);

  tallyRing = lv_obj_create(scrRun);
  lv_obj_set_size(tallyRing, 238, 238);
  lv_obj_center(tallyRing);
  lv_obj_set_style_radius(tallyRing, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(tallyRing, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(tallyRing, 5, 0);
  lv_obj_set_style_border_color(tallyRing, lv_color_hex(kColTallyRed), 0);
  lv_obj_set_style_pad_all(tallyRing, 0, 0);
  lv_obj_clear_flag(tallyRing, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_clear_flag(tallyRing, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(tallyRing, LV_OBJ_FLAG_HIDDEN);
  activeTallyMode = TallyMode::Off;
}

void buildEdit() {
  scrEdit = lv_obj_create(nullptr);
  styleScreen(scrEdit);

  studio_ui::RoundPageHeaderOptions headerOptions;
  headerOptions.onBack = onBackFromEdit;
  headerOptions.panelColor = kColPanel;
  headerOptions.textColor = kColText;
  const studio_ui::RoundPageHeader header =
      studio_ui::createRoundPageHeader(scrEdit, headerOptions);
  editTitle = header.title;

  editBody = lv_obj_create(scrEdit);
  lv_obj_set_size(editBody, 188, 158);
  lv_obj_align(editBody, LV_ALIGN_TOP_MID, 0,
               studio_ui::kRoundPageContentY);
  lv_obj_set_style_bg_opa(editBody, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(editBody, 0, 0);
  lv_obj_set_style_pad_all(editBody, 2, 0);
  lv_obj_set_style_pad_row(editBody, 3, 0);
  lv_obj_set_flex_flow(editBody, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_scroll_dir(editBody, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(editBody, LV_SCROLLBAR_MODE_OFF);

}

void ensureScreens() {
  if (scrList == nullptr) {
    buildList();
  }
  if (scrRun == nullptr) {
    buildRun();
  }
  if (scrEdit == nullptr) {
    buildEdit();
  }
}

void showListView() {
  ensureScreens();
  closeAddOverlay();
  closeSettings();
  closeRecordingGuard();
  ui::closeRenamePrompt();
  creatingScene = false;
  view = View::List;
  borrowedDeviceOpen = false;
  refreshList();
  lv_scr_load(scrList);
}

void showRunView(studio::SceneId sceneId) {
  ensureScreens();
  closeAddOverlay();
  closeSettings();
  closeRecordingGuard();
  ui::closeRenamePrompt();
  creatingScene = false;
  if (currentScene != sceneId) {
    clearArmAutoStart();
    clearCutGuardState();
  }
  currentScene = sceneId;
  if (sceneId != studio::kInvalidSceneId) {
    lastUsedScene = sceneId;
  }
  view = View::Run;
  borrowedDeviceOpen = false;
  const studio::SceneProgress& progress = studio::scenes().progress();
  const bool alreadyHeld =
      progress.sceneId == sceneId && studio::scenes().holdsLinks() &&
      (progress.phase == studio::ScenePhase::Ready ||
       progress.phase == studio::ScenePhase::IdleArmed ||
       progress.phase == studio::ScenePhase::Failed ||
       progress.phase == studio::ScenePhase::Completed ||
       progress.phase == studio::ScenePhase::Connecting ||
       progress.phase == studio::ScenePhase::RunningStart ||
       progress.phase == studio::ScenePhase::RunningStop);
  if (!alreadyHeld) {
    studio::scenes().prepare(sceneId);
  }
  refreshRun();
  lv_scr_load(scrRun);
}

void showEditView(studio::SceneId sceneId, bool startList) {
  ensureScreens();
  closeAddOverlay();
  closeSettings();
  closeRecordingGuard();
  ui::closeRenamePrompt();
  currentScene = sceneId;
  editingStart = startList;
  confirmUseGenerated = false;
  view = View::Edit;
  borrowedDeviceOpen = false;
  refreshEdit();
  lv_scr_load(scrEdit);
}

}  // namespace

void tick() {
  if (!visible) return;
  if (picker_shell::active()) picker_shell::tick();
  if (view != View::Run) return;
  const uint32_t now = millis();
  if (stopHolding && !stopHoldTriggered &&
      studio::panelSettings().get().cutGuard &&
      static_cast<uint32_t>(now - stopHoldStartedMs) >= kCutHoldMs) {
    stopHolding = false;
    stopHoldTriggered = true;
    executeStopNow();
    return;
  }
  if (now - lastRefreshMs < 200) {
    return;
  }
  lastRefreshMs = now;
  refreshRun();
}

bool active() { return visible; }

bool deviceControlOpen() { return visible && borrowedDeviceOpen; }

void returnFromDeviceControl() {
  if (!deviceControlOpen()) {
    return;
  }
  borrowedDeviceOpen = false;
  refreshRun();
  lv_scr_load(scrRun);
  ui::releaseInactiveScreens();
}

void show() {
  visible = true;
  lastRefreshMs = 0;
  ui::parkForScreenRebuild();
  showListView();
  ui::releaseInactiveScreens();
}

void showRun(studio::SceneId sceneId) {
  if (sceneId == studio::kInvalidSceneId ||
      studio::scenes().find(sceneId) == nullptr) {
    show();
    return;
  }
  visible = true;
  lastRefreshMs = 0;
  ui::parkForScreenRebuild();
  showRunView(sceneId);
  ui::releaseInactiveScreens();
}

studio::SceneId quickRollSceneId() {
  if (lastUsedScene != studio::kInvalidSceneId) {
    const studio::SceneRecord* rec = studio::scenes().find(lastUsedScene);
    if (rec != nullptr && rec->enabled && rec->startCount > 0) {
      return rec->sceneId;
    }
  }
  for (size_t i = 0; i < studio::scenes().count(); ++i) {
    const studio::SceneRecord* rec = studio::scenes().at(i);
    if (rec != nullptr && rec->enabled && rec->startCount > 0) {
      return rec->sceneId;
    }
  }
  return studio::kInvalidSceneId;
}

bool blocksBackNavigation() {
  if (!visible) {
    return false;
  }
  if (recordingGuardOverlay != nullptr) {
    return true;
  }
  if (view == View::Run) {
    const studio::SceneProgress& progress = studio::scenes().progress();
    return isSceneRecordingOrStarting() ||
           (progress.sceneId == currentScene &&
            progress.phase == studio::ScenePhase::RunningStop);
  }
  return false;
}

void destroyInactiveScreens() {
  lv_obj_t* currentActive = lv_scr_act();
  if (scrList != nullptr && scrList != currentActive) {
    lv_obj_del(scrList);
    scrList = nullptr;
    listBody = nullptr;
  }
  if (scrRun != nullptr && scrRun != currentActive) {
    for (uint8_t i = 0; i < runChipCount; ++i) {
      stopChipAnimation(runChips[i]);
      runChips[i] = RunChip{};
    }
    runChipCount = 0;
    if (tallyRing != nullptr) {
      lv_anim_del(tallyRing, setChipBorderOpacity);
    }
    activeTallyMode = TallyMode::Off;
    lv_obj_del(scrRun);
    scrRun = nullptr;
    tallyRing = nullptr;
    runTitle = nullptr;
    runPhase = nullptr;
    runDetail = nullptr;
    runChipRow = nullptr;
    startButton = nullptr;
    stopButton = nullptr;
    prepareCancelButton = nullptr;
    settingsButton = nullptr;
  }
  if (scrEdit != nullptr && scrEdit != currentActive) {
    lv_obj_del(scrEdit);
    scrEdit = nullptr;
    editBody = nullptr;
    editTitle = nullptr;
    editAdvanceButton = nullptr;
  }
}

void hide() {
  if (!visible) {
    return;
  }
  closeAddOverlay();
  closeSettings();
  closeRecordingGuard();
  ui::closeRenamePrompt();
  releaseHeldScene();
  visible = false;
  borrowedDeviceOpen = false;
  creatingScene = false;
  view = View::List;
  currentScene = studio::kInvalidSceneId;
}

void release() {
  if (visible) {
    return;
  }
  destroyInactiveScreens();
}

void handleShortPress() {
  if (!visible || view != View::Run || ui::renamePromptActive() ||
      settingsOverlay != nullptr || recordingGuardOverlay != nullptr ||
      picker_shell::active()) {
    return;
  }
  refreshRun();
  if (!lv_obj_has_state(stopButton, LV_STATE_DISABLED)) {
    onStop(nullptr);
  } else if (!lv_obj_has_state(startButton, LV_STATE_DISABLED)) {
    onStart(nullptr);
  }
}

void handleLongPress() {
  if (!visible) {
    return;
  }
  if (recordingGuardOverlay != nullptr) {
    closeRecordingGuard();
    return;
  }
  if (ui::renamePromptActive()) {
    ui::closeRenamePrompt();
    return;
  }
  if (settingsOverlay != nullptr) {
    closeSettings();
    return;
  }
  if (picker_shell::handleBack()) {
    return;
  }
  if (view == View::Edit) {
    onBackFromEdit(nullptr);
    return;
  }
  if (view == View::Run) {
    onBackToList(nullptr);
    return;
  }
  hide();
  ui::showHome();
}

#ifdef UI_SIMULATOR
void simShowList() {
  visible = true;
  showListView();
}

studio::SceneId simBeginAddFlow() {
  visible = true;
  showListView();
  onAddBlank(nullptr);
  return currentScene;
}

bool simAdvanceAddFlow() {
  const bool wasStart = creatingScene && editingStart;
  onCreationNext(nullptr);
  return wasStart && creatingScene && !editingStart;
}

bool simFinishAddFlow() {
  const bool wasStop = creatingScene && !editingStart;
  onCreationFinish(nullptr);
  return wasStop && creatingScene && ui::renamePromptActive();
}

bool simAddFlowActive() { return creatingScene; }

void simShowRun(studio::SceneId sceneId) {
  visible = true;
  creatingScene = false;
  showRunView(sceneId);
}

void simShowEditStart(studio::SceneId sceneId) {
  visible = true;
  creatingScene = false;
  showEditView(sceneId, true);
}

void simShowEditStop(studio::SceneId sceneId) {
  visible = true;
  creatingScene = false;
  showEditView(sceneId, false);
}

void simShowSettings(studio::SceneId sceneId) {
  visible = true;
  // Avoid prepare side-effects for a static settings screenshot.
  ensureScreens();
  closeAddOverlay();
  currentScene = sceneId;
  view = View::Run;
  refreshRun();
  lv_scr_load(scrRun);
  buildSettingsOverlay();
}

void simOpenSettings() { onOpenSettings(nullptr); }

void simOpenDeviceControl(studio::InstanceId instanceId) {
  lv_event_t event{};
  event.user_data = reinterpret_cast<void*>(
      static_cast<uintptr_t>(instanceId));
  onOpenDeviceControl(&event);
}

void simShowRecordingGuard() { buildRecordingGuard(); }
void simDismissRecordingGuard() { closeRecordingGuard(); }
bool simRecordingGuardVisible() { return recordingGuardOverlay != nullptr; }
void simClickStopButton() { onStop(nullptr); }

bool scrollLastSettingsActionIntoView(bool requireOverflow) {
  if (settingsBody == nullptr ||
      !lv_obj_has_flag(settingsBody, LV_OBJ_FLAG_SCROLLABLE)) {
    return false;
  }
  lv_obj_update_layout(settingsBody);
  const uint32_t count = lv_obj_get_child_cnt(settingsBody);
  if (count == 0) {
    return false;
  }
  const lv_coord_t scrollBottom = lv_obj_get_scroll_bottom(settingsBody);
  lv_obj_t* action = lv_obj_get_child(settingsBody, count - 1);
  lv_obj_scroll_to_view(action, LV_ANIM_OFF);
  lv_obj_update_layout(settingsBody);
  lv_area_t bodyArea;
  lv_area_t actionArea;
  lv_obj_get_coords(settingsBody, &bodyArea);
  lv_obj_get_coords(action, &actionArea);
  return (!requireOverflow ||
          (scrollBottom > 0 && lv_obj_get_scroll_y(settingsBody) > 0)) &&
         actionArea.y1 >= bodyArea.y1 && actionArea.y2 <= bodyArea.y2;
}

bool simScrollSettingsToDelete() {
  return scrollLastSettingsActionIntoView(true);
}

bool simDeleteCurrentScene() {
  if (!scrollLastSettingsActionIntoView(false)) {
    return false;
  }
  const studio::SceneId sceneId = currentScene;
  const bool confirming = deleteSceneArmed;
  const uint32_t count = lv_obj_get_child_cnt(settingsBody);
  lv_obj_t* action = lv_obj_get_child(settingsBody, count - 1);
  lv_event_send(action, LV_EVENT_CLICKED, nullptr);
  return confirming ? studio::scenes().find(sceneId) == nullptr
                    : deleteSceneArmed;
}

studio::SceneId simDuplicateCurrentScene() {
  const studio::SceneId sourceId = currentScene;
  onDuplicateScene(nullptr);
  return currentScene != sourceId ? currentScene : studio::kInvalidSceneId;
}

bool simShowingList() { return visible && view == View::List; }

bool simShowingEdit() { return visible && view == View::Edit; }

bool simAddStepAtListEnd() {
  const uint32_t count = editBody != nullptr ? lv_obj_get_child_cnt(editBody) : 0;
  if (count == 0) {
    return false;
  }
  lv_obj_t* last = lv_obj_get_child(editBody, count - 1);
  if (last == nullptr || lv_obj_get_child_cnt(last) == 0) {
    return false;
  }
  lv_obj_t* button = lv_obj_get_child(last, 0);
  if (button == nullptr || lv_obj_get_child_cnt(button) == 0) {
    return false;
  }
  const bool centered =
      lv_obj_get_x(button) + lv_obj_get_width(button) / 2 ==
      lv_obj_get_width(last) / 2;
  return centered &&
         std::strcmp(lv_label_get_text(lv_obj_get_child(button, 0)),
                     "+ Add step") == 0;
}

bool simDeleteStep(uint8_t index) {
  if (editBody == nullptr || index + 1 >= lv_obj_get_child_cnt(editBody)) {
    return false;
  }
  lv_obj_t* row = lv_obj_get_child(editBody, index);
  if (row == nullptr || lv_obj_get_child_cnt(row) < 4) return false;
  lv_obj_t* trash = lv_obj_get_child(row, 3);
  return trash != nullptr && lv_event_send(trash, LV_EVENT_CLICKED, nullptr) ==
                                 LV_RES_OK;
}

uint8_t simRenderedStepCount() {
  const uint32_t children =
      editBody != nullptr ? lv_obj_get_child_cnt(editBody) : 0;
  return children > 0 ? static_cast<uint8_t>(children - 1) : 0;
}

bool simClickStopModeAction() {
  const uint32_t count = editBody != nullptr ? lv_obj_get_child_cnt(editBody) : 0;
  if (count == 0) return false;
  lv_obj_t* actionRow = lv_obj_get_child(editBody, count - 1);
  if (actionRow == nullptr || lv_obj_get_child_cnt(actionRow) == 0) return false;
  lv_obj_t* button = lv_obj_get_child(actionRow, 0);
  return button != nullptr &&
         lv_event_send(button, LV_EVENT_CLICKED, nullptr) == LV_RES_OK;
}

const char* simEditTitleText() {
  return editTitle != nullptr ? lv_label_get_text(editTitle) : "";
}

void simShowAddStepCategory(studio::SceneId sceneId) {
  visible = true;
  showEditView(sceneId, true);
  picker_shell::simShowCategory(picker_shell::Mode::SceneStep);
}

void simShowAddStepDevice(studio::SceneId sceneId, studio::DeviceType category) {
  visible = true;
  showEditView(sceneId, true);
  picker_shell::simShowDeviceList(picker_shell::Mode::SceneStep, category);
}

void simShowAddStepAction(studio::SceneId sceneId, studio::InstanceId instanceId) {
  visible = true;
  showEditView(sceneId, true);
  picker_shell::simShowActions(picker_shell::Mode::SceneStep, instanceId);
}

void simOpenAddStepForDevice(studio::SceneId sceneId,
                             studio::InstanceId instanceId) {
  visible = true;
  showEditView(sceneId, true);
  ui::releaseInactiveScreens();
  editingStepIndex = kNoStepIndex;
  picker_shell::simShowActions(picker_shell::Mode::SceneStep, instanceId,
                               scenePickerCallbacks());
}

void simEditStep(studio::SceneId sceneId, bool startList, uint8_t index) {
  visible = true;
  showEditView(sceneId, startList);
  lv_event_t event{};
  event.user_data = reinterpret_cast<void*>(static_cast<uintptr_t>(index));
  onEditStep(&event);
}
#endif

}  // namespace scene_ui
