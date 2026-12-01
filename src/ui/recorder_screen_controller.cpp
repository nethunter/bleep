#include "ui/recorder_screen_controller.h"

#include <Arduino.h>

#include "core/device_manager.h"
#include "core/panel_settings.h"
#include "haptic_feedback.h"
#include "ui.h"

namespace studio_ui {
namespace {

constexpr uint32_t kCutConfirmWindowMs = 3000;
constexpr uint32_t kCutHoldMs = 500;

RecorderScreenController* activeGuardController = nullptr;

}  // namespace

bool RecorderScreenController::show(
    studio::InstanceId id, const recorder_shell::Options& options,
    const recorder_shell::Callbacks& callbacks, Refresh refresh) {
  if (!recorder_shell::ownedBy(owner_)) {
    if (recorder_shell::screen() != nullptr &&
        lv_scr_act() == recorder_shell::screen()) {
      ui::parkForScreenRebuild();
    }
    recorder_shell::destroyIdle();
    recorder_shell::acquire(owner_, options, callbacks);
  }

  instanceId_ = id;
  refresh_ = refresh;
  visible_ = studio::devices().acquire(
      instanceId_, studio::ConnectionOwner::Foreground);
  if (!visible_) {
    instanceId_ = studio::kInvalidInstanceId;
    refresh_ = nullptr;
    return false;
  }

  const studio::DeviceRuntimeState runtime =
      studio::devices().runtimeState(instanceId_);
  wasRecording_ = runtime.recording;
  wasConfirmedRecording_ = runtime.recording && runtime.recordingConfirmed;
  recordingSinceMs_ = runtime.recording ? millis() : 0;
  cutConfirmUntilMs_ = 0;
  droppedWhileRecording_ = false;
  lastRefreshMs_ = 0;
  updateTallyAndHaptics(false);
  if (refresh_ != nullptr) {
    refresh_();
  }
  lv_scr_load(recorder_shell::screen());
  ui::releaseInactiveScreens();
  return true;
}

void RecorderScreenController::hide() {
  if (activeGuardController == this) {
    recorder_shell::closeLeaveGuard();
    activeGuardController = nullptr;
  }
  if (visible_) {
    studio::devices().release(instanceId_,
                              studio::ConnectionOwner::Foreground);
  }
  visible_ = false;
  instanceId_ = studio::kInvalidInstanceId;
  refresh_ = nullptr;
  wasRecording_ = false;
  wasConfirmedRecording_ = false;
  recordingSinceMs_ = 0;
  cutConfirmUntilMs_ = 0;
  droppedWhileRecording_ = false;
}

void RecorderScreenController::release() {
  if (!visible_) {
    recorder_shell::release(owner_);
  }
}

void RecorderScreenController::updateTallyAndHaptics(bool emitHaptics) {
  if (!visible_ || instanceId_ == studio::kInvalidInstanceId ||
      !recorder_shell::ownedBy(owner_)) {
    return;
  }
  const uint32_t now = millis();
  if (cutConfirmUntilMs_ != 0 &&
      static_cast<int32_t>(now - cutConfirmUntilMs_) >= 0) {
    cutConfirmUntilMs_ = 0;
  }

  const studio::DeviceRuntimeState runtime =
      studio::devices().runtimeState(instanceId_);
  const bool connected = runtime.link == studio::LinkState::Connected;
  const bool recordingNow = connected && runtime.recording;
  const bool confirmedNow = recordingNow && runtime.recordingConfirmed;

  if (recordingNow && !wasRecording_) {
    recordingSinceMs_ = now;
    droppedWhileRecording_ = false;
  }
  if (emitHaptics) {
    if (confirmedNow && !wasConfirmedRecording_) {
      haptic_feedback::request(haptic_feedback::Pattern::Rolling);
    } else if (wasRecording_ && !recordingNow) {
      if (!connected || runtime.commandFailed) {
        droppedWhileRecording_ = true;
        haptic_feedback::request(haptic_feedback::Pattern::DropAlert);
      } else {
        haptic_feedback::request(haptic_feedback::Pattern::Stopped);
      }
    }
  } else if (wasRecording_ && !connected) {
    droppedWhileRecording_ = true;
  }

  if (!recordingNow) {
    cutConfirmUntilMs_ = 0;
    if (!droppedWhileRecording_) {
      recordingSinceMs_ = 0;
    }
  } else if (connected) {
    droppedWhileRecording_ = false;
  }

  wasRecording_ = recordingNow;
  wasConfirmedRecording_ = confirmedNow;

  recorder_shell::TallyState tally = recorder_shell::TallyState::Off;
  if (droppedWhileRecording_ || (recordingNow && runtime.commandFailed)) {
    tally = recorder_shell::TallyState::AlertPulse;
  } else if (confirmedNow) {
    tally = recorder_shell::TallyState::ConfirmedRed;
  } else if (recordingNow) {
    tally = recorder_shell::TallyState::Amber;
  }

  const uint32_t elapsedSec =
      recordingNow && recordingSinceMs_ != 0
          ? static_cast<uint32_t>(now - recordingSinceMs_) / 1000U
          : 0U;
  const bool cutArmed =
      cutConfirmUntilMs_ != 0 &&
      static_cast<int32_t>(now - cutConfirmUntilMs_) < 0;
  recorder_shell::setTally(tally, recordingNow, elapsedSec, cutArmed);
}

void RecorderScreenController::tick() {
  if (!visible_ || refresh_ == nullptr) {
    return;
  }
  const uint32_t now = millis();
  if (studio::panelSettings().get().cutGuard && wasRecording_ &&
      recorder_shell::consumeActionHoldCut(now, kCutHoldMs)) {
    cutConfirmUntilMs_ = 0;
    enqueueDirect(studio::CommandType::RecordStop);
    updateTallyAndHaptics(true);
    refresh_();
    return;
  }
  if (now - lastRefreshMs_ >= 200) {
    lastRefreshMs_ = now;
    updateTallyAndHaptics(true);
    refresh_();
  }
}

void RecorderScreenController::forceBack() {
  haptic_feedback::request(haptic_feedback::Pattern::Back);
  hide();
  ui::showDeviceParent();
}

void RecorderScreenController::back() {
  if (recorder_shell::leaveGuardActive()) {
    recorder_shell::closeLeaveGuard();
    activeGuardController = nullptr;
    return;
  }
  if (visible_ && instanceId_ != studio::kInvalidInstanceId) {
    const studio::DeviceRuntimeState runtime =
        studio::devices().runtimeState(instanceId_);
    if (runtime.recording && runtime.link == studio::LinkState::Connected) {
      activeGuardController = this;
      haptic_feedback::request(haptic_feedback::Pattern::Error);
      recorder_shell::showLeaveGuard(
          [] {
            if (activeGuardController != nullptr) {
              activeGuardController->cutConfirmUntilMs_ = 0;
              activeGuardController->enqueueDirect(
                  studio::CommandType::RecordStop);
              activeGuardController = nullptr;
            }
          },
          [] {
            RecorderScreenController* self = activeGuardController;
            activeGuardController = nullptr;
            if (self != nullptr) {
              self->forceBack();
            }
          },
          [] { activeGuardController = nullptr; });
      return;
    }
  }
  forceBack();
}

bool RecorderScreenController::enqueueDirect(studio::CommandType type) const {
  if (instanceId_ == studio::kInvalidInstanceId) {
    return false;
  }
  studio::DeviceCommand command;
  command.instanceId = instanceId_;
  command.type = type;
  return studio::devices().enqueue(command);
}

bool RecorderScreenController::enqueue(studio::CommandType type) {
  if (instanceId_ == studio::kInvalidInstanceId) {
    return false;
  }
  if (type == studio::CommandType::RecordStop &&
      studio::panelSettings().get().cutGuard) {
    const studio::DeviceRuntimeState runtime =
        studio::devices().runtimeState(instanceId_);
    if (runtime.recording) {
      const uint32_t now = millis();
      if (cutConfirmUntilMs_ != 0 &&
          static_cast<int32_t>(now - cutConfirmUntilMs_) < 0) {
        cutConfirmUntilMs_ = 0;
      } else {
        cutConfirmUntilMs_ = now + kCutConfirmWindowMs;
        haptic_feedback::request(haptic_feedback::Pattern::Press);
        updateTallyAndHaptics(false);
        if (refresh_ != nullptr) {
          refresh_();
        }
        return false;
      }
    }
  }
  return enqueueDirect(type);
}

}  // namespace studio_ui
