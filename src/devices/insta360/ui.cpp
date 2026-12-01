#include "devices/insta360/ui.h"

#include "core/device_manager.h"
#include "devices/insta360/state.h"
#include "ui/recorder_screen_controller.h"
#include "ui/recorder_shell.h"

namespace insta360_ui {
namespace {

constexpr uint32_t kAccent = 0xE53935;
constexpr uint32_t kReady = 0x2E7D5B;
constexpr auto kOwner = recorder_shell::Owner::Insta360;
studio_ui::RecorderScreenController controller(kOwner);

void enqueue(studio::CommandType type) {
  controller.enqueue(type);
}

bool canPowerOn(const studio::DeviceRecord* record,
                const studio::DeviceRuntimeState& runtime,
                const insta360::State* state) {
  if (state == nullptr || state->powerCommandPending ||
      runtime.link == studio::LinkState::Connected ||
      state->power == insta360::State::Power::PoweringOn ||
      state->power == insta360::State::Power::PoweringOff) {
    return false;
  }
  return state->power == insta360::State::Power::Off ||
         (record != nullptr && record->paired);
}

void action() {
  const studio::InstanceId instanceId = controller.instanceId();
  if (studio::devices().pendingAddCommitFailed(instanceId)) {
    studio::devices().retryPendingAdd(instanceId);
    return;
  }
  const auto* record = studio::devices().find(instanceId);
  const auto runtime = studio::devices().runtimeState(instanceId);
  const auto* state = static_cast<const insta360::State*>(
      studio::devices().specializedState(instanceId));
  if (canPowerOn(record, runtime, state)) {
    enqueue(studio::CommandType::CameraPowerOn);
    return;
  }
  if (runtime.link != studio::LinkState::Connected || state == nullptr ||
      runtime.commandPending) {
    return;
  }
  if (insta360::canStopRecording(*state)) {
    enqueue(studio::CommandType::RecordStop);
  } else if (insta360::canStartRecording(*state)) {
    enqueue(studio::CommandType::RecordStart);
  }
}

void power() {
  const studio::InstanceId instanceId = controller.instanceId();
  const auto* record = studio::devices().find(instanceId);
  const auto runtime = studio::devices().runtimeState(instanceId);
  const auto* state = static_cast<const insta360::State*>(
      studio::devices().specializedState(instanceId));
  if (canPowerOn(record, runtime, state)) {
    enqueue(studio::CommandType::CameraPowerOn);
  } else if (runtime.link == studio::LinkState::Connected && state != nullptr &&
             !state->powerCommandPending) {
    enqueue(studio::CommandType::CameraPowerOff);
  }
}

void back() {
  controller.back();
}

void refresh() {
  if (!recorder_shell::ownedBy(kOwner)) return;
  recorder_shell::View view;
  const studio::InstanceId instanceId = controller.instanceId();
  const auto* record = studio::devices().find(instanceId);
  view.title = record != nullptr ? record->displayName : "Insta360";
  const auto runtime = studio::devices().runtimeState(instanceId);
  const auto* state = static_cast<const insta360::State*>(
      studio::devices().specializedState(instanceId));

  if (studio::devices().pendingAddCommitFailed(instanceId)) {
    view.status = "COULDN'T SAVE";
    view.detail = "RETRY TO ADD DEVICE";
    view.actionLabel = "RETRY";
    view.actionEnabled = true;
    view.actionColor = kReady;
    recorder_shell::apply(view);
    return;
  }
  if (state != nullptr && state->power == insta360::State::Power::Off) {
    const bool wakeable = canPowerOn(record, runtime, state);
    view.status = state->powerCommandFailed ? "WAKE FAILED" : "CAMERA OFF";
    view.detail = state->powerCommandFailed ? "PRESS TO TRY AGAIN"
                                            : "PRESS TO TURN ON";
    view.actionLabel = state->powerCommandFailed ? "RETRY" : "TURN ON";
    view.actionColor = kReady;
    view.actionStyle = recorder_shell::ActionStyle::PowerOn;
    view.actionEnabled = wakeable;
    view.powerEnabled = wakeable;
    recorder_shell::apply(view);
    return;
  }
  if (state != nullptr &&
      state->power == insta360::State::Power::PoweringOn) {
    view.status = "POWERING ON...";
    view.detail = "WAITING FOR CAMERA";
    view.actionLabel = "WAIT";
    recorder_shell::apply(view);
    return;
  }
  if (state != nullptr &&
      state->power == insta360::State::Power::PoweringOff) {
    view.status = "POWERING OFF...";
    view.detail = "WAITING FOR CAMERA";
    view.actionLabel = "WAIT";
    recorder_shell::apply(view);
    return;
  }
  if (runtime.link != studio::LinkState::Connected || state == nullptr) {
    const bool wakeable = canPowerOn(record, runtime, state);
    view.status = wakeable ? "DISCONNECTED"
                           : (runtime.link == studio::LinkState::Scanning
                                  ? "PAIRING..."
                                  : "DISCONNECTED");
    view.detail = wakeable ? "PRESS TO TURN ON" : "PAIR CAMERA REMOTE";
    view.actionLabel = wakeable ? "TURN ON" : "WAITING";
    view.actionColor = wakeable ? kReady : kAccent;
    view.actionStyle = wakeable ? recorder_shell::ActionStyle::PowerOn
                                : recorder_shell::ActionStyle::Standard;
    view.actionEnabled = wakeable;
    view.powerEnabled = wakeable;
    recorder_shell::apply(view);
    return;
  }

  const bool recording = insta360::canStopRecording(*state);
  const bool photoBusy = state->photo != insta360::State::Photo::Unknown &&
                         state->photo != insta360::State::Photo::Idle;
  view.powerEnabled = !runtime.commandPending && !recording && !photoBusy;
  if (state->powerCommandFailed) {
    view.status = "POWER OFF FAILED";
    view.detail = "CAMERA STILL CONNECTED";
    view.actionLabel = "WAIT";
    view.actionEnabled = false;
    view.actionColor = kReady;
  } else if (state->recording == insta360::State::Recording::Starting) {
    view.status = "STARTING...";
    view.detail = "WAITING FOR CAMERA";
    view.actionLabel = "WAIT";
    view.actionColor = kAccent;
  } else if (state->recording == insta360::State::Recording::Stopping) {
    view.status = "STOPPING...";
    view.detail = "WAITING FOR CAMERA";
    view.actionLabel = "WAIT";
    view.actionColor = kAccent;
  } else if (recording) {
    view.status = state->lastTriggerFailed ? "STOP FAILED" : "RECORDING";
    view.detail = "CAMERA CONFIRMED";
    view.actionLabel = "STOP";
    view.actionEnabled = !runtime.commandPending;
    view.actionColor = kAccent;
  } else if (insta360::canStartRecording(*state)) {
    view.status = state->lastTriggerFailed ? "START FAILED" : "READY";
    view.detail = state->recordingConfirmed ? "CAMERA CONFIRMED"
                                            : "STATE PENDING";
    view.actionLabel = runtime.commandPending ? "WAIT" : "START";
    view.actionEnabled = !runtime.commandPending;
    view.actionColor = kReady;
  } else if (state->photo == insta360::State::Photo::Starting ||
             state->photo == insta360::State::Photo::Capturing) {
    view.status = "CAPTURING...";
    view.detail = "CAMERA CONFIRMED";
    view.actionLabel = "WAIT";
    view.actionColor = kAccent;
  } else if (state->photo == insta360::State::Photo::Saving) {
    view.status = "SAVING...";
    view.detail = "CAMERA CONFIRMED";
    view.actionLabel = "WAIT";
    view.actionColor = kAccent;
  } else if (state->photo == insta360::State::Photo::Idle) {
    view.status = "PHOTO READY";
    view.detail = "CAMERA CONFIRMED";
    view.actionLabel = "VIDEO MODE NEEDED";
    view.actionEnabled = false;
    view.actionColor = kReady;
  } else {
    view.status = "SYNCING...";
    view.detail = "WAITING FOR CAMERA STATE";
    view.actionLabel = "WAIT";
    view.actionEnabled = false;
    view.actionColor = kReady;
  }
  recorder_shell::apply(view);
}

}  // namespace

void show(studio::InstanceId id) {
  recorder_shell::Options options;
  options.enablePower = true;
  recorder_shell::Callbacks callbacks;
  callbacks.onBack = back;
  callbacks.onAction = action;
  callbacks.onPower = power;
  controller.show(id, options, callbacks, refresh);
}

void hide() { controller.hide(); }

void release() { controller.release(); }

bool active() { return controller.active(); }

void tick() { controller.tick(); }

void handleShortPress() { action(); }
void handleLongPress() { back(); }

}  // namespace insta360_ui
