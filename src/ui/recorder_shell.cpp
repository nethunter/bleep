#include "ui/recorder_shell.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "fonts/ui_fonts.h"
#include "haptic_feedback.h"
#include "ui/round_page.h"
#include "ui/title_marquee.h"

namespace recorder_shell {

namespace {

constexpr uint32_t kBg = 0x05070A;
constexpr uint32_t kPanel = 0x171B22;
constexpr uint32_t kAccent = 0xE53935;
constexpr uint32_t kAlert = 0xFF2D2D;
constexpr uint32_t kWarn = 0xF2B84B;
constexpr uint32_t kWarnAction = 0xC67A18;
constexpr uint32_t kReady = 0x2E7D5B;
constexpr uint32_t kPowerRing = 0x35C7F2;
constexpr uint32_t kPowerFill = 0x132A3A;
constexpr uint32_t kText = 0xF3F4F6;
constexpr uint32_t kMuted = 0x8A94A6;

Owner currentOwner = Owner::None;
lv_obj_t* root = nullptr;
lv_obj_t* tallyRing = nullptr;
lv_obj_t* titleLabel = nullptr;
lv_obj_t* statusLabel = nullptr;
lv_obj_t* detailLabel = nullptr;
lv_obj_t* powerButton = nullptr;
lv_obj_t* actionRing = nullptr;
lv_obj_t* actionButton = nullptr;
lv_obj_t* actionIcon = nullptr;
lv_obj_t* actionLabel = nullptr;
lv_obj_t* timerLabel = nullptr;
lv_obj_t* unknownControls = nullptr;
lv_obj_t* unknownStart = nullptr;
lv_obj_t* unknownStop = nullptr;
lv_obj_t* leaveGuardOverlay = nullptr;
bool powerFeature = false;
bool unknownFeature = false;
TallyState activeTally = TallyState::Off;
bool cutArmedState = false;
bool powerActionVisual = false;
bool actionHolding = false;
bool actionHoldTriggered = false;
uint32_t actionHoldStartedMs = 0;

Callbacks callbacks {};
void (*guardOnStop)() = nullptr;
void (*guardOnLeave)() = nullptr;
void (*guardOnCancel)() = nullptr;

void setRingOpa(void* object, int32_t value) {
  lv_obj_set_style_border_opa(static_cast<lv_obj_t*>(object),
                              static_cast<lv_opa_t>(value), 0);
}

void showUnknownControls(bool show) {
  if (!unknownFeature || unknownControls == nullptr || actionRing == nullptr) {
    return;
  }
  if (show) {
    lv_obj_add_flag(actionRing, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(unknownControls, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_clear_flag(actionRing, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(unknownControls, LV_OBJ_FLAG_HIDDEN);
  }
}

void setAction(const char* label, uint32_t color, bool enabled,
               ActionStyle style) {
  showUnknownControls(false);
  const bool powerStyle = !cutArmedState && style == ActionStyle::PowerOn;
  powerActionVisual = powerStyle;
  const char* shownLabel = cutArmedState ? "CUT?" : label;
  const uint32_t ringColor =
      cutArmedState ? kWarnAction : (powerStyle ? kPowerRing : color);
  const uint32_t fillColor =
      !enabled ? kPanel
               : (cutArmedState ? kWarnAction
                                : (powerStyle ? kPowerFill : color));
  studio_ui::setLabelTextIfChanged(actionLabel, shownLabel);
  lv_obj_set_style_border_color(actionRing, lv_color_hex(ringColor), 0);
  lv_obj_set_style_bg_color(actionButton, lv_color_hex(fillColor), 0);
#if defined(UI_FONT_ROBOTO)
  const bool showPowerIcon = false;
#else
  const bool showPowerIcon = powerStyle;
#endif
  if (actionIcon != nullptr) {
    if (showPowerIcon) {
      lv_obj_clear_flag(actionIcon, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_add_flag(actionIcon, LV_OBJ_FLAG_HIDDEN);
    }
  }
  lv_obj_set_style_text_font(actionLabel,
                             showPowerIcon ? UI_FONT_14 : UI_FONT_16, 0);
  if (showPowerIcon) {
    lv_obj_align(actionLabel, LV_ALIGN_CENTER, 0, 16);
  } else if (timerLabel != nullptr &&
             !lv_obj_has_flag(timerLabel, LV_OBJ_FLAG_HIDDEN)) {
    lv_obj_align(actionLabel, LV_ALIGN_CENTER, 0, -11);
  } else {
    lv_obj_center(actionLabel);
  }
  if (enabled) {
    lv_obj_clear_state(actionButton, LV_STATE_DISABLED);
  } else {
    lv_obj_add_state(actionButton, LV_STATE_DISABLED);
  }
}

void setPowerEnabled(bool enabled) {
  if (!powerFeature || powerButton == nullptr) {
    return;
  }
  if (enabled) {
    lv_obj_clear_state(powerButton, LV_STATE_DISABLED);
  } else {
    lv_obj_add_state(powerButton, LV_STATE_DISABLED);
  }
}

void onBack(lv_event_t*) {
  if (callbacks.onBack != nullptr) {
    callbacks.onBack();
  }
}

void onAction(lv_event_t*) {
  if (actionHoldTriggered) {
    actionHoldTriggered = false;
    return;
  }
  if (callbacks.onAction != nullptr) {
    callbacks.onAction();
  }
}

void onActionPressed(lv_event_t*) {
  actionHolding = true;
  actionHoldTriggered = false;
  actionHoldStartedMs = millis();
}

void onActionReleased(lv_event_t*) {
  actionHolding = false;
}

void onUnknownStart(lv_event_t*) {
  if (callbacks.onUnknownStart != nullptr) {
    callbacks.onUnknownStart();
  }
}

void onUnknownStop(lv_event_t*) {
  if (callbacks.onUnknownStop != nullptr) {
    callbacks.onUnknownStop();
  }
}

void onPower(lv_event_t*) {
  if (callbacks.onPower != nullptr) {
    callbacks.onPower();
  }
}

void onGuardStopClick(lv_event_t*) {
  void (*cb)() = guardOnStop;
  closeLeaveGuard();
  if (cb != nullptr) cb();
}

void onGuardLeaveClick(lv_event_t*) {
  void (*cb)() = guardOnLeave;
  closeLeaveGuard();
  if (cb != nullptr) cb();
}

void onGuardCancelClick(lv_event_t*) {
  void (*cb)() = guardOnCancel;
  closeLeaveGuard();
  if (cb != nullptr) cb();
}

lv_obj_t* makeGuardButton(lv_obj_t* parent, const char* text, uint32_t color,
                          lv_event_cb_t callback) {
  lv_obj_t* btn = lv_btn_create(parent);
  lv_obj_set_style_bg_color(btn, lv_color_hex(color), 0);
  lv_obj_set_style_radius(btn, 8, 0);
  lv_obj_set_style_shadow_width(btn, 0, 0);
  lv_obj_add_event_cb(btn, callback, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* label = lv_label_create(btn);
  lv_label_set_text(label, text);
  lv_obj_set_style_text_font(label, UI_FONT_14, 0);
  lv_obj_set_style_text_color(label, lv_color_hex(kText), 0);
  lv_obj_center(label);
  return btn;
}

lv_obj_t* createUnknownButton(lv_obj_t* parent, const char* label, uint32_t color,
                              lv_event_cb_t callback) {
  lv_obj_t* button = lv_btn_create(parent);
  lv_obj_set_size(button, 78, 62);
  lv_obj_set_style_radius(button, 24, 0);
  lv_obj_set_style_bg_color(button, lv_color_hex(color), 0);
  lv_obj_set_style_shadow_width(button, 0, 0);
  lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* text = lv_label_create(button);
  lv_label_set_text(text, label);
  lv_obj_set_style_text_font(text, UI_FONT_16, 0);
  lv_obj_set_style_text_color(text, lv_color_hex(kText), 0);
  lv_obj_center(text);
  return button;
}

void clearPointers() {
  closeLeaveGuard();
  if (tallyRing != nullptr) {
    lv_anim_del(tallyRing, setRingOpa);
  }
  currentOwner = Owner::None;
  root = nullptr;
  tallyRing = nullptr;
  titleLabel = nullptr;
  statusLabel = nullptr;
  detailLabel = nullptr;
  powerButton = nullptr;
  actionRing = nullptr;
  actionButton = nullptr;
  actionIcon = nullptr;
  actionLabel = nullptr;
  timerLabel = nullptr;
  unknownControls = nullptr;
  unknownStart = nullptr;
  unknownStop = nullptr;
  powerFeature = false;
  unknownFeature = false;
  activeTally = TallyState::Off;
  cutArmedState = false;
  powerActionVisual = false;
  actionHolding = false;
  actionHoldTriggered = false;
  callbacks = {};
}

bool destroyIfIdle() {
  if (root == nullptr) {
    return true;
  }
  if (lv_scr_act() == root) {
    return false;
  }
  if (tallyRing != nullptr) {
    lv_anim_del(tallyRing, setRingOpa);
  }
  lv_obj_del(root);
  clearPointers();
  return true;
}

void build(const Options& options, const Callbacks& nextCallbacks) {
  callbacks = nextCallbacks;
  powerFeature = options.enablePower;
  unknownFeature = options.enableUnknownControls;
  activeTally = TallyState::Off;
  cutArmedState = false;
  powerActionVisual = false;
  actionHolding = false;
  actionHoldTriggered = false;

  root = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(root, lv_color_hex(kBg), 0);
  lv_obj_set_style_text_color(root, lv_color_hex(kText), 0);
  lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);

  studio_ui::RoundPageHeaderOptions headerOptions;
  headerOptions.onBack = onBack;
  headerOptions.panelColor = kPanel;
  headerOptions.textColor = kText;
  if (powerFeature) {
    headerOptions.actionSymbol = LV_SYMBOL_POWER;
    headerOptions.onAction = onPower;
  }
  const studio_ui::RoundPageHeader header =
      studio_ui::createRoundPageHeader(root, headerOptions);
  titleLabel = header.title;
  powerButton = header.action;

  statusLabel = lv_label_create(root);
  lv_obj_set_style_text_font(statusLabel, UI_FONT_16, 0);
  lv_obj_set_style_text_color(statusLabel, lv_color_hex(kText), 0);
  lv_obj_align(statusLabel, LV_ALIGN_TOP_MID, 0, 56);

  detailLabel = lv_label_create(root);
  lv_obj_set_width(detailLabel, powerFeature ? 184 : 180);
  lv_obj_set_style_text_align(detailLabel, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(detailLabel, UI_FONT_14, 0);
  lv_obj_set_style_text_color(detailLabel, lv_color_hex(kMuted), 0);
  lv_obj_align(detailLabel, LV_ALIGN_TOP_MID, 0, 76);

  actionRing = lv_obj_create(root);
  lv_obj_set_size(actionRing, 126, 126);
  lv_obj_align(actionRing, LV_ALIGN_BOTTOM_MID, 0, -10);
  lv_obj_set_style_radius(actionRing, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(actionRing, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(actionRing, 3, 0);
  lv_obj_set_style_pad_all(actionRing, 6, 0);
  lv_obj_clear_flag(actionRing, LV_OBJ_FLAG_SCROLLABLE);

  actionButton = lv_btn_create(actionRing);
  lv_obj_set_size(actionButton, 110, 110);
  lv_obj_center(actionButton);
  lv_obj_set_style_radius(actionButton, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_shadow_width(actionButton, 0, 0);
  lv_obj_add_event_cb(actionButton, onAction, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_event_cb(actionButton, onActionPressed, LV_EVENT_PRESSED, nullptr);
  lv_obj_add_event_cb(actionButton, onActionReleased, LV_EVENT_RELEASED,
                      nullptr);
  lv_obj_add_event_cb(actionButton, onActionReleased, LV_EVENT_PRESS_LOST,
                      nullptr);

  actionIcon = lv_label_create(actionButton);
  lv_label_set_text(actionIcon, LV_SYMBOL_POWER);
  lv_obj_set_style_text_font(actionIcon, UI_FONT_20, 0);
  lv_obj_set_style_text_color(actionIcon, lv_color_hex(kPowerRing), 0);
  lv_obj_align(actionIcon, LV_ALIGN_CENTER, 0, -14);
  lv_obj_add_flag(actionIcon, LV_OBJ_FLAG_HIDDEN);

  actionLabel = lv_label_create(actionButton);
  lv_obj_set_style_text_align(actionLabel, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(actionLabel, UI_FONT_16, 0);
  lv_obj_set_style_text_color(actionLabel, lv_color_hex(kText), 0);
  lv_obj_center(actionLabel);

  timerLabel = lv_label_create(actionButton);
  lv_obj_set_style_text_align(timerLabel, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(timerLabel, UI_FONT_14, 0);
  lv_obj_set_style_text_color(timerLabel, lv_color_hex(kText), 0);
  lv_label_set_text(timerLabel, "00:00");
  lv_obj_align(timerLabel, LV_ALIGN_CENTER, 0, 15);
  lv_obj_add_flag(timerLabel, LV_OBJ_FLAG_HIDDEN);

  if (unknownFeature) {
    unknownControls = lv_obj_create(root);
    lv_obj_set_size(unknownControls, 180, 82);
    lv_obj_align(unknownControls, LV_ALIGN_BOTTOM_MID, 0, -34);
    lv_obj_set_style_bg_opa(unknownControls, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(unknownControls, 0, 0);
    lv_obj_set_style_pad_all(unknownControls, 0, 0);
    lv_obj_clear_flag(unknownControls, LV_OBJ_FLAG_SCROLLABLE);
    unknownStart =
        createUnknownButton(unknownControls, "START", kReady, onUnknownStart);
    lv_obj_align(unknownStart, LV_ALIGN_LEFT_MID, 4, 0);
    unknownStop =
        createUnknownButton(unknownControls, "STOP", kAccent, onUnknownStop);
    lv_obj_align(unknownStop, LV_ALIGN_RIGHT_MID, -4, 0);
    lv_obj_add_flag(unknownControls, LV_OBJ_FLAG_HIDDEN);
  }

  tallyRing = lv_obj_create(root);
  lv_obj_set_size(tallyRing, 238, 238);
  lv_obj_center(tallyRing);
  lv_obj_set_style_radius(tallyRing, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(tallyRing, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(tallyRing, 5, 0);
  lv_obj_set_style_border_color(tallyRing, lv_color_hex(kAccent), 0);
  lv_obj_set_style_pad_all(tallyRing, 0, 0);
  lv_obj_clear_flag(tallyRing, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_clear_flag(tallyRing, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(tallyRing, LV_OBJ_FLAG_HIDDEN);
}

}  // namespace

void acquire(Owner owner, const Options& options, const Callbacks& nextCallbacks) {
  if (ownedBy(owner)) {
    callbacks = nextCallbacks;
    return;
  }
  if (!destroyIfIdle()) {
    return;
  }
  build(options, nextCallbacks);
  currentOwner = owner;
}

void release(Owner owner) {
  if (!ownedBy(owner)) {
    return;
  }
  destroyIfIdle();
}

void destroyIdle() { destroyIfIdle(); }

bool ownedBy(Owner owner) {
  return root != nullptr && currentOwner == owner;
}

lv_obj_t* screen() { return root; }

void apply(const View& view) {
#if defined(ARDUINO)
  // Trace what the operator sees so serial captures can be matched to the
  // screen (status/detail strings are static literals).
  static const char* lastStatus = nullptr;
  static const char* lastDetail = nullptr;
  if (view.status != lastStatus || view.detail != lastDetail) {
    lastStatus = view.status;
    lastDetail = view.detail;
#if ARDUINO_USB_CDC_ON_BOOT
    Serial0.printf("recorder_ui status=\"%s\" detail=\"%s\"\n", view.status,
                   view.detail);
#else
    Serial.printf("recorder_ui status=\"%s\" detail=\"%s\"\n", view.status,
                  view.detail);
#endif
  }
#endif
  if (root == nullptr) {
    return;
  }
  studio_ui::setLabelTextIfChanged(titleLabel,
                                   view.title != nullptr ? view.title : "");
  studio_ui::setLabelTextIfChanged(statusLabel,
                                   view.status != nullptr ? view.status : "");
  studio_ui::setLabelTextIfChanged(
      detailLabel,
      cutArmedState ? "TAP AGAIN TO CUT"
                    : (view.detail != nullptr ? view.detail : ""));
  setPowerEnabled(view.powerEnabled);
  if (view.showUnknownControls && unknownFeature) {
    showUnknownControls(true);
    return;
  }
  setAction(view.actionLabel != nullptr ? view.actionLabel : "WAITING",
            view.actionColor, view.actionEnabled, view.actionStyle);
}

void setTally(TallyState state, bool showTimer, uint32_t elapsedSec,
              bool cutConfirmArmed) {
  if (root == nullptr) {
    return;
  }
  cutArmedState = cutConfirmArmed;
  if (state != activeTally && tallyRing != nullptr) {
    lv_anim_del(tallyRing, setRingOpa);
    activeTally = state;
    if (state == TallyState::Off) {
      lv_obj_add_flag(tallyRing, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_clear_flag(tallyRing, LV_OBJ_FLAG_HIDDEN);
      lv_obj_set_style_border_opa(tallyRing, LV_OPA_COVER, 0);
      if (state == TallyState::ConfirmedRed) {
        lv_obj_set_style_border_color(tallyRing, lv_color_hex(kAccent), 0);
      } else if (state == TallyState::Amber) {
        lv_obj_set_style_border_color(tallyRing, lv_color_hex(kWarn), 0);
      } else {
        lv_obj_set_style_border_color(tallyRing, lv_color_hex(kAlert), 0);
        lv_anim_t anim;
        lv_anim_init(&anim);
        lv_anim_set_var(&anim, tallyRing);
        lv_anim_set_exec_cb(&anim, setRingOpa);
        lv_anim_set_values(&anim, LV_OPA_20, LV_OPA_COVER);
        lv_anim_set_time(&anim, 350);
        lv_anim_set_playback_time(&anim, 350);
        lv_anim_set_repeat_count(&anim, LV_ANIM_REPEAT_INFINITE);
        lv_anim_set_path_cb(&anim, lv_anim_path_ease_in_out);
        lv_anim_start(&anim);
      }
    }
  }
  if (timerLabel != nullptr && actionLabel != nullptr) {
    if (showTimer) {
      char buf[16];
      std::snprintf(buf, sizeof(buf), "%02lu:%02lu",
                    static_cast<unsigned long>(elapsedSec / 60U),
                    static_cast<unsigned long>(elapsedSec % 60U));
      studio_ui::setLabelTextIfChanged(timerLabel, buf);
      lv_obj_clear_flag(timerLabel, LV_OBJ_FLAG_HIDDEN);
      lv_obj_align(actionLabel, LV_ALIGN_CENTER, 0, -11);
    } else {
      lv_obj_add_flag(timerLabel, LV_OBJ_FLAG_HIDDEN);
      if (!powerActionVisual) {
        lv_obj_center(actionLabel);
      }
    }
  }
}

void showLeaveGuard(void (*onStop)(), void (*onLeave)(), void (*onCancel)()) {
  closeLeaveGuard();
  guardOnStop = onStop;
  guardOnLeave = onLeave;
  guardOnCancel = onCancel;
  leaveGuardOverlay = lv_obj_create(lv_layer_top());
  lv_obj_set_size(leaveGuardOverlay, 238, 238);
  lv_obj_center(leaveGuardOverlay);
  lv_obj_set_style_radius(leaveGuardOverlay, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(leaveGuardOverlay, lv_color_hex(kBg), 0);
  lv_obj_set_style_border_color(leaveGuardOverlay, lv_color_hex(kAccent), 0);
  lv_obj_set_style_border_width(leaveGuardOverlay, 3, 0);
  lv_obj_set_style_pad_all(leaveGuardOverlay, 0, 0);
  lv_obj_clear_flag(leaveGuardOverlay, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t* title = lv_label_create(leaveGuardOverlay);
  lv_obj_set_width(title, 180);
  lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(title, UI_FONT_16, 0);
  lv_obj_set_style_text_color(title, lv_color_hex(kAccent), 0);
  lv_label_set_text(title, "STILL RECORDING");
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 38);

  lv_obj_t* detail = lv_label_create(leaveGuardOverlay);
  lv_obj_set_width(detail, 174);
  lv_label_set_long_mode(detail, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(detail, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(detail, UI_FONT_12, 0);
  lv_obj_set_style_text_color(detail, lv_color_hex(kMuted), 0);
  lv_label_set_text(detail, "Stop recording before\nleaving this screen?");
  lv_obj_align(detail, LV_ALIGN_TOP_MID, 0, 68);

  lv_obj_t* stopBtn =
      makeGuardButton(leaveGuardOverlay, "Stop", kAccent, onGuardStopClick);
  lv_obj_set_size(stopBtn, 138, 32);
  lv_obj_align(stopBtn, LV_ALIGN_TOP_MID, 0, 108);

  lv_obj_t* leaveBtn =
      makeGuardButton(leaveGuardOverlay, "Leave", kPanel, onGuardLeaveClick);
  lv_obj_set_size(leaveBtn, 138, 30);
  lv_obj_align(leaveBtn, LV_ALIGN_TOP_MID, 0, 146);

  lv_obj_t* cancelBtn = makeGuardButton(leaveGuardOverlay, "Keep rolling", kBg,
                                        onGuardCancelClick);
  lv_obj_set_size(cancelBtn, 118, 26);
  lv_obj_set_style_border_color(cancelBtn, lv_color_hex(kMuted), 0);
  lv_obj_set_style_border_width(cancelBtn, 1, 0);
  lv_obj_set_style_text_font(lv_obj_get_child(cancelBtn, 0), UI_FONT_12, 0);
  lv_obj_align(cancelBtn, LV_ALIGN_BOTTOM_MID, 0, -24);
}

void closeLeaveGuard() {
  if (leaveGuardOverlay != nullptr) {
    lv_obj_del(leaveGuardOverlay);
    leaveGuardOverlay = nullptr;
  }
  guardOnStop = nullptr;
  guardOnLeave = nullptr;
  guardOnCancel = nullptr;
}

bool leaveGuardActive() { return leaveGuardOverlay != nullptr; }

bool blocksBackNavigation() {
  return root != nullptr && lv_scr_act() == root &&
         (leaveGuardOverlay != nullptr || activeTally != TallyState::Off);
}

bool consumeActionHoldCut(uint32_t nowMs, uint32_t holdMs) {
  if (!actionHolding || actionHoldTriggered) {
    return false;
  }
  if (static_cast<uint32_t>(nowMs - actionHoldStartedMs) >= holdMs) {
    actionHolding = false;
    actionHoldTriggered = true;
    return true;
  }
  return false;
}

#if defined(UI_SIMULATOR)
bool simClickAction() {
  if (root == nullptr || actionButton == nullptr ||
      lv_obj_has_state(actionButton, LV_STATE_DISABLED)) {
    return false;
  }
  return lv_event_send(actionButton, LV_EVENT_CLICKED, nullptr) == LV_RES_OK;
}
#endif

}  // namespace recorder_shell
