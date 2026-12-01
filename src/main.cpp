#define LGFX_USE_V1

#include <Arduino.h>
#include <Wire.h>
#include <esp_sntp.h>
#include <esp_task_wdt.h>
#include <lvgl.h>
#include <LovyanGFX.hpp>
#include <sys/time.h>

#include <cstdlib>
#include <cstring>
#include <ctime>

#include "build_info.h"
#include "driver_config.h"
#if CONFIG_BLE_RUNTIME_ENABLED
#include "core/ble/ble_runtime.h"
#endif
#include "core/device_manager.h"
#include "core/panel_settings.h"
#include "core/scene_service.h"
#include "core/system_info.h"
#include "core/wifi_arbiter.h"
#include "fonts/ui_fonts.h"
#include "haptic_feedback.h"
#include "firmware_update.h"
#include "wifi_configuration.h"
#include "ui.h"
#include "portal_service.h"
#if CONFIG_DRIVER_CANON_BLE
#include "devices/canon_ble/client.h"
#endif

#if ARDUINO_USB_CDC_ON_BOOT
#define DEBUG_PORT Serial0
#else
#define DEBUG_PORT Serial
#endif

#ifndef DISPLAY_RGB_ORDER
#define DISPLAY_RGB_ORDER 0
#endif

#ifndef DISPLAY_FLUSH_SWAP565
#define DISPLAY_FLUSH_SWAP565 1
#endif

namespace board {
constexpr int lcdDc = 2;
constexpr int lcdCs = 10;
constexpr int lcdSck = 6;
constexpr int lcdMosi = 7;
constexpr int i2cSda = 4;
constexpr int i2cScl = 5;
constexpr int button = 1;
constexpr int touchInt = 0;

constexpr uint8_t ioExpanderAddr = 0x43;
constexpr uint8_t touchAddr = 0x15;
constexpr uint8_t rtcAddr = 0x51;
constexpr uint8_t ioDirectionReg = 0x03;
constexpr uint8_t ioOutputReg = 0x05;
constexpr uint8_t ioHighZReg = 0x07;
constexpr uint8_t ioVibrationMotor = 0;
constexpr uint8_t ioPanelPower = 4;
constexpr uint8_t ioTouchPower = 3;
constexpr uint8_t ioBacklight = 2;

#ifndef TOUCH_SWAP_XY
constexpr bool touchSwapXy = false;
#else
constexpr bool touchSwapXy = TOUCH_SWAP_XY;
#endif

#ifndef TOUCH_INVERT_X
constexpr bool touchInvertX = false;
#else
constexpr bool touchInvertX = TOUCH_INVERT_X;
#endif

#ifndef TOUCH_INVERT_Y
constexpr bool touchInvertY = false;
#else
constexpr bool touchInvertY = TOUCH_INVERT_Y;
#endif

constexpr uint32_t i2cFreq = 400000;
constexpr uint16_t i2cTimeoutMs = 15;
constexpr uint8_t i2cRecoveryThreshold = 3;
constexpr uint32_t i2cRecoveryCooldownMs = 1000;
constexpr uint32_t touchReprobeIntervalMs = 2000;
constexpr uint32_t rtcSyncPollIntervalMs = 5000;
constexpr uint32_t taskWatchdogTimeoutSec = 8;
constexpr uint16_t screenWidth = 240;
constexpr uint16_t screenHeight = 240;
// Keep DMA double buffering, but use narrow partial-render strips so the
// ESP32-C3 can initialize Wi-Fi while concurrent BLE links remain active.
// Fifteen rows divides the 240-line panel evenly into 16 flushes.
constexpr uint16_t drawBufferRows = 15;
constexpr uint32_t buttonDebounceMs = 35;
constexpr uint32_t buttonLongPressMs = 700;
constexpr uint32_t buttonHomePressMs = 2000;
}  // namespace board

class CrowPanelDisplay : public lgfx::LGFX_Device {
 public:
  CrowPanelDisplay() {
    auto busCfg = bus_.config();
    busCfg.spi_host = SPI2_HOST;
    busCfg.spi_mode = 0;
    busCfg.freq_write = 80000000;
    busCfg.freq_read = 20000000;
    busCfg.spi_3wire = true;
    busCfg.use_lock = true;
    busCfg.dma_channel = SPI_DMA_CH_AUTO;
    busCfg.pin_sclk = board::lcdSck;
    busCfg.pin_mosi = board::lcdMosi;
    busCfg.pin_miso = -1;
    busCfg.pin_dc = board::lcdDc;
    bus_.config(busCfg);
    panel_.setBus(&bus_);

    auto panelCfg = panel_.config();
    panelCfg.pin_cs = board::lcdCs;
    panelCfg.pin_rst = -1;
    panelCfg.pin_busy = -1;
    panelCfg.memory_width = board::screenWidth;
    panelCfg.memory_height = board::screenHeight;
    panelCfg.panel_width = board::screenWidth;
    panelCfg.panel_height = board::screenHeight;
    panelCfg.offset_x = 0;
    panelCfg.offset_y = 0;
    panelCfg.offset_rotation = 0;
    panelCfg.dummy_read_pixel = 8;
    panelCfg.dummy_read_bits = 1;
    panelCfg.readable = false;
    panelCfg.invert = true;
    panelCfg.rgb_order = DISPLAY_RGB_ORDER != 0;
    panelCfg.dlen_16bit = false;
    panelCfg.bus_shared = false;
    panel_.config(panelCfg);
    setPanel(&panel_);
  }

 private:
  lgfx::Bus_SPI bus_;
  lgfx::Panel_GC9A01 panel_;
};

CrowPanelDisplay display;

static lv_disp_draw_buf_t drawBuf;
static lv_color_t lvBuf1[board::screenWidth * board::drawBufferRows];
static lv_color_t lvBuf2[board::screenWidth * board::drawBufferRows];
static lv_disp_drv_t dispDrv;
static lv_indev_drv_t touchDrv;

static bool touchPresent = false;
static uint8_t activeTouchAddr = board::touchAddr;
static uint8_t touchChipId = 0;
static uint8_t ioOutputState = 0;
static bool backlightOn = false;
static uint8_t consecutiveI2cErrors = 0;
static bool i2cRecovering = false;
static uint32_t lastI2cRecoveryMs = 0;
static uint32_t lastTouchReprobeMs = 0;
static bool rtcSeededOnBoot = false;
static bool rtcSyncedThisSession = false;
static uint32_t lastRtcSyncPollMs = 0;
static bool taskWdtActive = false;
static studio::ScreenAutoOff screenAutoOff;

// Hook for integrator/UI to surface a fault-reset or recovered-scene notice
// via ui::showBootNotice(pendingBootNotice()) once merged.
const char* pendingBootNotice() { return studio::bootNotice(); }

void enableTaskWatchdog() {
  const esp_err_t initErr =
      esp_task_wdt_init(board::taskWatchdogTimeoutSec, true);
  const esp_err_t addErr = esp_task_wdt_add(nullptr);
  if (initErr == ESP_OK || addErr == ESP_OK) {
    taskWdtActive = true;
    esp_task_wdt_reset();
  }
  DEBUG_PORT.printf("wdt event=init timeout_s=%lu init=%d add=%d\n",
                    static_cast<unsigned long>(board::taskWatchdogTimeoutSec),
                    static_cast<int>(initErr), static_cast<int>(addErr));
}

void feedTaskWatchdog() {
  if (taskWdtActive) {
    esp_task_wdt_reset();
  }
}

studio::LinkState currentLink() {
  return studio::devices()
      .runtimeState(studio::devices().foregroundInstance())
      .link;
}

const char* linkLabel(studio::LinkState link) {
  switch (link) {
    case studio::LinkState::Disconnected:
      return "disconnected";
    case studio::LinkState::Scanning:
      return "scanning";
    case studio::LinkState::Connecting:
      return "connecting";
    case studio::LinkState::Connected:
      return "connected";
  }
  return "unknown";
}

void logRuntimeStats(const char* event, const studio::SystemInfo* cached = nullptr) {
  const studio::SystemInfo info =
      cached != nullptr ? *cached : studio::systemInfo();
  DEBUG_PORT.printf(
      "runtime event=%s uptime_ms=%lu link=%s free_heap=%lu min_free_heap=%lu "
      "max_alloc=%lu wifi=%s reset=%s fault=%u nvs=%lu/%lu\n",
      event, static_cast<unsigned long>(millis()), linkLabel(currentLink()),
      static_cast<unsigned long>(info.freeHeap),
      static_cast<unsigned long>(info.minimumFreeHeap),
      static_cast<unsigned long>(info.largestFreeBlock), info.wifiState,
      info.resetReason, info.resetWasFault ? 1u : 0u,
      static_cast<unsigned long>(info.nvsUsedEntries),
      static_cast<unsigned long>(info.nvsTotalEntries));
}

enum class DebugDevicePhase : uint8_t {
  Idle,
  WaitingForReady,
  WaitingForDispatch,
  WaitingForConfirmation,
};

struct DebugDeviceCommand {
  DebugDevicePhase phase = DebugDevicePhase::Idle;
  studio::InstanceId instanceId = studio::kInvalidInstanceId;
  studio::CommandType command = studio::CommandType::Refresh;
  int32_t value0 = 0;
  int32_t value1 = 0;
  int32_t value2 = 0;
  uint32_t requestId = 0;
  uint32_t deadlineMs = 0;
};

DebugDeviceCommand debugDeviceCommand;

const char* debugDeviceAction(studio::CommandType command) {
  switch (command) {
    case studio::CommandType::TurnOn: return "on";
    case studio::CommandType::TurnOff: return "off";
    case studio::CommandType::SetLightCct: return "cct";
    case studio::CommandType::SetLightRgb: return "rgb";
    default: return "other";
  }
}

studio::Capability debugDeviceCapability(studio::CommandType command) {
  switch (command) {
    case studio::CommandType::TurnOn: return studio::Capability::TurnOn;
    case studio::CommandType::SetLightCct: return studio::Capability::SetLightCct;
    case studio::CommandType::SetLightRgb: return studio::Capability::SetLightRgb;
    default: return studio::Capability::TurnOff;
  }
}

void finishDebugDeviceCommand(const char* result) {
  DEBUG_PORT.printf(
      "debug_device event=complete instance=%lu action=%s result=%s\n",
      static_cast<unsigned long>(debugDeviceCommand.instanceId),
      debugDeviceAction(debugDeviceCommand.command), result);
  studio::devices().release(debugDeviceCommand.instanceId,
                            studio::ConnectionOwner::Sequence);
  debugDeviceCommand = DebugDeviceCommand{};
}

void beginDebugDeviceCommand(studio::InstanceId instanceId,
                             studio::CommandType command, int32_t value0 = 0,
                             int32_t value1 = 0, int32_t value2 = 0) {
  if (debugDeviceCommand.phase != DebugDevicePhase::Idle) {
    DEBUG_PORT.println("debug_device event=begin result=busy");
    return;
  }
  const studio::DeviceRecord* record = studio::devices().find(instanceId);
  const studio::Capability capability = debugDeviceCapability(command);
  if (record == nullptr ||
      (studio::devices().profile(instanceId).capabilities &
       studio::capabilityBit(capability)) == 0) {
    DEBUG_PORT.printf(
        "debug_device event=begin instance=%lu action=%s result=invalid_target\n",
        static_cast<unsigned long>(instanceId), debugDeviceAction(command));
    return;
  }
  if (studio::scenes().busy() ||
      studio::devices().ownedBy(instanceId, studio::ConnectionOwner::Sequence)) {
    DEBUG_PORT.printf(
        "debug_device event=begin instance=%lu action=%s result=scene_busy\n",
        static_cast<unsigned long>(instanceId), debugDeviceAction(command));
    return;
  }
  if (!studio::devices().acquire(instanceId,
                                 studio::ConnectionOwner::Sequence)) {
    DEBUG_PORT.printf(
        "debug_device event=begin instance=%lu action=%s result=acquire_failed\n",
        static_cast<unsigned long>(instanceId), debugDeviceAction(command));
    return;
  }
  debugDeviceCommand.phase = DebugDevicePhase::WaitingForReady;
  debugDeviceCommand.instanceId = instanceId;
  debugDeviceCommand.command = command;
  debugDeviceCommand.value0 = value0;
  debugDeviceCommand.value1 = value1;
  debugDeviceCommand.value2 = value2;
  debugDeviceCommand.deadlineMs = millis() + 30000;
  DEBUG_PORT.printf(
      "debug_device event=begin instance=%lu action=%s result=waiting\n",
      static_cast<unsigned long>(instanceId), debugDeviceAction(command));
}

void pollDebugDeviceCommand() {
  if (std::strcmp(build_info::kReleaseChannel, "local") != 0 ||
      debugDeviceCommand.phase == DebugDevicePhase::Idle)
    return;
  if (static_cast<int32_t>(millis() - debugDeviceCommand.deadlineMs) >= 0) {
    finishDebugDeviceCommand("timeout");
    return;
  }

  const studio::DeviceRuntimeState runtime =
      studio::devices().runtimeState(debugDeviceCommand.instanceId);
  if (debugDeviceCommand.phase == DebugDevicePhase::WaitingForReady) {
    if (!runtime.protocolReady) return;
    studio::DeviceCommand command;
    command.instanceId = debugDeviceCommand.instanceId;
    command.type = debugDeviceCommand.command;
    command.value0 = debugDeviceCommand.value0;
    command.value1 = debugDeviceCommand.value1;
    command.value2 = debugDeviceCommand.value2;
    if (!studio::devices().enqueue(command, &debugDeviceCommand.requestId)) {
      finishDebugDeviceCommand("queue_full");
      return;
    }
    debugDeviceCommand.phase = DebugDevicePhase::WaitingForDispatch;
    DEBUG_PORT.printf(
        "debug_device event=dispatch instance=%lu action=%s request=%lu\n",
        static_cast<unsigned long>(debugDeviceCommand.instanceId),
        debugDeviceAction(debugDeviceCommand.command),
        static_cast<unsigned long>(debugDeviceCommand.requestId));
    return;
  }

  if (debugDeviceCommand.phase == DebugDevicePhase::WaitingForDispatch) {
    studio::CommandResult result;
    if (!studio::devices().takeResult(debugDeviceCommand.requestId, result))
      return;
    if (result.status != studio::CommandStatus::Succeeded) {
      DEBUG_PORT.printf(
          "debug_device event=dispatch_result instance=%lu action=%s status=%u\n",
          static_cast<unsigned long>(debugDeviceCommand.instanceId),
          debugDeviceAction(debugDeviceCommand.command),
          static_cast<unsigned>(result.status));
      finishDebugDeviceCommand("dispatch_failed");
      return;
    }
    debugDeviceCommand.phase = DebugDevicePhase::WaitingForConfirmation;
    return;
  }

  if (!runtime.commandPending) {
    finishDebugDeviceCommand(runtime.commandFailed ? "confirmation_failed"
                                                   : "confirmed");
  }
}

void runDebugCommand(char* command) {
  if (std::strcmp(build_info::kReleaseChannel, "local") != 0) return;

  static constexpr char kDeviceOnPrefix[] = "device on ";
  static constexpr char kDeviceOffPrefix[] = "device off ";
  const char* deviceIdText = nullptr;
  studio::CommandType deviceCommand = studio::CommandType::Refresh;
  if (std::strncmp(command, kDeviceOnPrefix, sizeof(kDeviceOnPrefix) - 1) == 0) {
    deviceIdText = command + sizeof(kDeviceOnPrefix) - 1;
    deviceCommand = studio::CommandType::TurnOn;
  } else if (std::strncmp(command, kDeviceOffPrefix,
                          sizeof(kDeviceOffPrefix) - 1) == 0) {
    deviceIdText = command + sizeof(kDeviceOffPrefix) - 1;
    deviceCommand = studio::CommandType::TurnOff;
  }
  if (deviceIdText != nullptr) {
    char* end = nullptr;
    const unsigned long value = std::strtoul(deviceIdText, &end, 10);
    if (end == deviceIdText || *end != '\0' || value == 0) {
      DEBUG_PORT.println("debug_device event=begin result=invalid_id");
      return;
    }
    beginDebugDeviceCommand(static_cast<studio::InstanceId>(value),
                            deviceCommand);
    return;
  }

  static constexpr char kCctPrefix[] = "device cct ";
  static constexpr char kRgbPrefix[] = "device rgb ";
  const bool isCct =
      std::strncmp(command, kCctPrefix, sizeof(kCctPrefix) - 1) == 0;
  const bool isRgb =
      std::strncmp(command, kRgbPrefix, sizeof(kRgbPrefix) - 1) == 0;
  if (isCct || isRgb) {
    // "device cct <instance> <kelvin> <brightness>" and
    // "device rgb <instance> <rrggbb> <brightness>" exercise the look paths
    // that scenes use, so colour behaviour can be measured without the panel.
    const char* cursor = command + (isCct ? sizeof(kCctPrefix) - 1
                                          : sizeof(kRgbPrefix) - 1);
    char* end = nullptr;
    const unsigned long instance = std::strtoul(cursor, &end, 10);
    if (end == cursor || instance == 0) {
      DEBUG_PORT.println("debug_device event=begin result=invalid_id");
      return;
    }
    cursor = end;
    const unsigned long value = std::strtoul(cursor, &end, isRgb ? 16 : 10);
    if (end == cursor) {
      DEBUG_PORT.println("debug_device event=begin result=invalid_value");
      return;
    }
    cursor = end;
    const unsigned long brightness = std::strtoul(cursor, &end, 10);
    if (end == cursor || *end != '\0' || brightness > 100) {
      DEBUG_PORT.println("debug_device event=begin result=invalid_brightness");
      return;
    }
    beginDebugDeviceCommand(static_cast<studio::InstanceId>(instance),
                            isRgb ? studio::CommandType::SetLightRgb
                                  : studio::CommandType::SetLightCct,
                            static_cast<int32_t>(value),
                            static_cast<int32_t>(brightness), 0);
    return;
  }

  static constexpr char kStartPrefix[] = "scene start ";
  if (std::strncmp(command, kStartPrefix, sizeof(kStartPrefix) - 1) == 0) {
    char* end = nullptr;
    const unsigned long value =
        std::strtoul(command + sizeof(kStartPrefix) - 1, &end, 10);
    if (end == command + sizeof(kStartPrefix) - 1 || *end != '\0') {
      DEBUG_PORT.println("debug_scene event=start result=invalid_id");
      return;
    }
    const studio::SceneId sceneId = static_cast<studio::SceneId>(value);
    const studio::SceneRunStatus status = studio::scenes().start(sceneId);
    DEBUG_PORT.printf("debug_scene event=start scene=%lu status=%u\n", value,
                      static_cast<unsigned>(status));
    return;
  }
  if (std::strcmp(command, "scene stop") == 0) {
    const studio::SceneRunStatus status = studio::scenes().stop();
    DEBUG_PORT.printf("debug_scene event=stop status=%u\n",
                      static_cast<unsigned>(status));
    return;
  }
  if (std::strcmp(command, "scene cancel") == 0) {
    studio::scenes().cancel();
    DEBUG_PORT.println("debug_scene event=cancel result=ok");
    return;
  }
  // Bench access to the configuration Portal without touching the panel. The
  // serial console already requires physical access, so this keeps ADR-027's
  // physically-entered boundary for the operator while letting a tethered
  // host open the same screen the Settings tile does.
#if CONFIG_DRIVER_CANON_BLE
  static constexpr char kCanonBackoffPrefix[] = "canon backoff ";
  if (std::strncmp(command, kCanonBackoffPrefix,
                   sizeof(kCanonBackoffPrefix) - 1) == 0) {
    char* end = nullptr;
    const unsigned long value =
        std::strtoul(command + sizeof(kCanonBackoffPrefix) - 1, &end, 10);
    if (end == command + sizeof(kCanonBackoffPrefix) - 1 || *end != '\0' ||
        value > 60000) {
      DEBUG_PORT.println("debug_canon event=backoff result=invalid_value");
      return;
    }
    canon_ble::setRetryBackoffCapForDebug(static_cast<uint16_t>(value));
    DEBUG_PORT.printf("debug_canon event=backoff cap_ms=%lu\n", value);
    return;
  }
#endif
  static constexpr char kDeviceShowPrefix[] = "device show ";
  if (std::strncmp(command, kDeviceShowPrefix,
                   sizeof(kDeviceShowPrefix) - 1) == 0) {
    char* end = nullptr;
    const unsigned long value =
        std::strtoul(command + sizeof(kDeviceShowPrefix) - 1, &end, 10);
    if (end == command + sizeof(kDeviceShowPrefix) - 1 || *end != '\0' ||
        value == 0) {
      DEBUG_PORT.println("debug_device event=show result=invalid_id");
      return;
    }
    // Same path as tapping the row in Devices: foreground ownership and the
    // device's own control screen.
    ui::showDevice(static_cast<studio::InstanceId>(value));
    DEBUG_PORT.printf("debug_device event=show instance=%lu\n", value);
    return;
  }
  if (std::strcmp(command, "device home") == 0) {
    ui::showHome();
    DEBUG_PORT.println("debug_device event=home result=ok");
    return;
  }
  if (std::strcmp(command, "heap") == 0) {
    const studio::SystemInfo info = studio::systemInfo();
    DEBUG_PORT.printf(
        "debug_heap free_heap=%lu min_free_heap=%lu max_alloc=%lu wifi=%s\n",
        static_cast<unsigned long>(info.freeHeap),
        static_cast<unsigned long>(info.minimumFreeHeap),
        static_cast<unsigned long>(info.largestFreeBlock), info.wifiState);
    return;
  }
  if (std::strcmp(command, "portal start") == 0) {
    ui::showPortal();
    DEBUG_PORT.printf("debug_portal event=start active=%u status=%s\n",
                      portal::active() ? 1u : 0u, portal::statusText());
    return;
  }
  if (std::strcmp(command, "portal stop") == 0) {
    portal::stop();
    ui::showHome();
    DEBUG_PORT.println("debug_portal event=stop result=ok");
    return;
  }
  DEBUG_PORT.println("debug event=command result=unknown");
}

void pollDebugSerial() {
  if (std::strcmp(build_info::kReleaseChannel, "local") != 0) return;
  static char command[48] = {};
  static size_t length = 0;
  while (DEBUG_PORT.available() > 0) {
    const char value = static_cast<char>(DEBUG_PORT.read());
    if (value == '\r') continue;
    if (value == '\n') {
      command[length] = '\0';
      if (length > 0) runDebugCommand(command);
      length = 0;
      continue;
    }
    if (length + 1 < sizeof(command)) {
      command[length++] = value;
    } else {
      length = 0;
      DEBUG_PORT.println("debug event=command result=too_long");
    }
  }
}

bool i2cWrite8(uint8_t addr, uint8_t reg, uint8_t value) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool i2cWriteBytes(uint8_t addr, uint8_t reg, const uint8_t* data, size_t len) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  for (size_t i = 0; i < len; ++i) {
    Wire.write(data[i]);
  }
  return Wire.endTransmission() == 0;
}

bool i2cRead(uint8_t addr, uint8_t reg, uint8_t* data, size_t len) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) {
    return false;
  }
  if (Wire.requestFrom(static_cast<int>(addr), static_cast<int>(len)) != len) {
    return false;
  }
  for (size_t i = 0; i < len; ++i) {
    data[i] = Wire.read();
  }
  return true;
}

bool i2cDevicePresent(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

void scanI2cBus() {
  DEBUG_PORT.print("I2C:");
  int found = 0;
  for (uint8_t addr = 1; addr < 0x7F; ++addr) {
    if (i2cDevicePresent(addr)) {
      found++;
      DEBUG_PORT.printf(" %02X", addr);
    }
  }
  if (found == 0) {
    DEBUG_PORT.print(" none");
  }
  DEBUG_PORT.println();
}

bool initTouch(bool logFailure = true);

void recoverI2cBus(bool bypassCooldown = false) {
  if (i2cRecovering) return;
  const uint32_t now = millis();
  if (!bypassCooldown && lastI2cRecoveryMs != 0 &&
      static_cast<uint32_t>(now - lastI2cRecoveryMs) <
          board::i2cRecoveryCooldownMs) {
    return;
  }
  i2cRecovering = true;
  lastI2cRecoveryMs = now;
  consecutiveI2cErrors = 0;
  DEBUG_PORT.println("i2c event=recovery_begin");

  // 9-SCL-clock bus clear to release a slave holding SDA low, followed by a
  // clean STOP condition before restarting the I2C peripheral.
  Wire.end();
  pinMode(board::i2cSda, INPUT_PULLUP);
  pinMode(board::i2cScl, OUTPUT);
  digitalWrite(board::i2cScl, HIGH);
  delayMicroseconds(10);
  for (int i = 0; i < 9; ++i) {
    digitalWrite(board::i2cScl, LOW);
    delayMicroseconds(10);
    digitalWrite(board::i2cScl, HIGH);
    delayMicroseconds(10);
  }
  pinMode(board::i2cSda, OUTPUT);
  digitalWrite(board::i2cSda, LOW);
  delayMicroseconds(10);
  digitalWrite(board::i2cScl, HIGH);
  delayMicroseconds(10);
  digitalWrite(board::i2cSda, HIGH);
  delayMicroseconds(10);
  pinMode(board::i2cSda, INPUT_PULLUP);

  Wire.begin(board::i2cSda, board::i2cScl, board::i2cFreq);
  Wire.setTimeOut(board::i2cTimeoutMs);

  // Re-sync PI4IOE5V6408 registers, force the haptic motor bit OFF so a
  // mid-buzz glitch can never stick the motor ON, and power-cycle CST816D
  // via ioTouchPower (P3).
  constexpr uint8_t enabledPins =
      (1U << board::ioVibrationMotor) | (1U << 1) | (1U << board::ioBacklight) |
      (1U << board::ioTouchPower) | (1U << board::ioPanelPower);
  i2cWrite8(board::ioExpanderAddr, board::ioDirectionReg, enabledPins);
  i2cWrite8(board::ioExpanderAddr, board::ioHighZReg,
            static_cast<uint8_t>(~enabledPins));
  const uint8_t safeState =
      (ioOutputState & ~(1U << board::ioVibrationMotor)) |
      (1U << board::ioPanelPower);
  const uint8_t touchOffState = safeState & ~(1U << board::ioTouchPower);
  i2cWrite8(board::ioExpanderAddr, board::ioOutputReg, touchOffState);
  delay(15);
  ioOutputState = safeState | (1U << board::ioTouchPower);
  const bool expanderOk =
      i2cWrite8(board::ioExpanderAddr, board::ioOutputReg, ioOutputState);
  delay(50);

  touchPresent = initTouch(false);
  feedTaskWatchdog();
  DEBUG_PORT.printf("i2c event=recovery_done expander=%u touch=%u\n",
                    expanderOk ? 1u : 0u, touchPresent ? 1u : 0u);
  i2cRecovering = false;
}

void recordI2cError() {
  if (i2cRecovering) return;
  if (consecutiveI2cErrors < 255U) {
    ++consecutiveI2cErrors;
  }
  if (consecutiveI2cErrors >= board::i2cRecoveryThreshold) {
    recoverI2cBus(false);
  }
}

bool ioSetPin(uint8_t pin, bool high) {
  if (high) {
    ioOutputState |= (1U << pin);
  } else {
    ioOutputState &= ~(1U << pin);
  }
  if (i2cWrite8(board::ioExpanderAddr, board::ioOutputReg, ioOutputState)) {
    consecutiveI2cErrors = 0;
    return true;
  }
  if (pin == board::ioVibrationMotor && !high) {
    // Immediate retry + bus recovery on motor-OFF failure so haptics can never
    // stick ON continuously during an audio take.
    if (i2cWrite8(board::ioExpanderAddr, board::ioOutputReg, ioOutputState)) {
      consecutiveI2cErrors = 0;
      return true;
    }
    recoverI2cBus(true);
    return false;
  }
  recordI2cError();
  return false;
}

void setBacklight(bool on) {
  backlightOn = on;
  ioSetPin(board::ioBacklight, on);
}

void initIoExpander() {
  constexpr uint8_t enabledPins =
      (1U << board::ioVibrationMotor) | (1U << 1) | (1U << board::ioBacklight) |
      (1U << board::ioTouchPower) | (1U << board::ioPanelPower);

  ioOutputState = 0;
  backlightOn = false;
  i2cWrite8(board::ioExpanderAddr, board::ioOutputReg, ioOutputState);
  i2cWrite8(board::ioExpanderAddr, board::ioDirectionReg, enabledPins);
  i2cWrite8(board::ioExpanderAddr, board::ioHighZReg,
            static_cast<uint8_t>(~enabledPins));
  // Bring up touch and panel rails together in one settle window; keep
  // backlight OFF until the first Home frame finishes flushing.
  ioOutputState = (1U << board::ioTouchPower) | (1U << board::ioPanelPower);
  i2cWrite8(board::ioExpanderAddr, board::ioOutputReg, ioOutputState);
  delay(80);
}

void setHapticMotor(bool enabled) {
  ioSetPin(board::ioVibrationMotor, enabled);
}

bool initTouch(bool logFailure) {
  activeTouchAddr = board::touchAddr;

  pinMode(board::touchInt, OUTPUT);
  digitalWrite(board::touchInt, HIGH);
  delay(1);
  digitalWrite(board::touchInt, LOW);
  delay(1);
  pinMode(board::touchInt, INPUT);

  if (!i2cDevicePresent(activeTouchAddr)) {
    if (logFailure) {
      DEBUG_PORT.printf("No CST816D at 0x%02X\n", activeTouchAddr);
    }
    return false;
  }

  i2cRead(activeTouchAddr, 0xA7, &touchChipId, 1);
  i2cWrite8(activeTouchAddr, 0xFE, 0xFF);
  DEBUG_PORT.printf("CST816D 0x%02X id 0x%02X\n", activeTouchAddr, touchChipId);
  return true;
}

bool readTouchRaw(uint16_t& rawX, uint16_t& rawY) {
  uint8_t data[5] = {};
  if (!i2cRead(activeTouchAddr, 0x02, data, sizeof(data))) {
    recordI2cError();
    return false;
  }
  consecutiveI2cErrors = 0;
  if ((data[0] & 0x0FU) == 0U) {
    return false;
  }
  rawX = static_cast<uint16_t>(((data[1] & 0x0FU) << 8) | data[2]);
  rawY = static_cast<uint16_t>(((data[3] & 0x0FU) << 8) | data[4]);
  return true;
}

void pollTouchReprobe(uint32_t now) {
  if (touchPresent) return;
  if (static_cast<uint32_t>(now - lastTouchReprobeMs) <
      board::touchReprobeIntervalMs) {
    return;
  }
  lastTouchReprobeMs = now;
  touchPresent = initTouch(false);
}

void seedTimeFromRtc() {
  uint8_t regs[7] = {};
  if (!i2cRead(board::rtcAddr, 0x02, regs, sizeof(regs))) {
    return;
  }
  int64_t epoch = 0;
  if (!studio::bm8563::decodeRegisters(regs, epoch)) {
    return;
  }
  timeval tv = {};
  tv.tv_sec = static_cast<time_t>(epoch);
  tv.tv_usec = 0;
  settimeofday(&tv, nullptr);
  rtcSeededOnBoot = true;
  DEBUG_PORT.printf("rtc event=seeded epoch=%lld\n",
                    static_cast<long long>(epoch));
}

void pollRtcSync(uint32_t now) {
  if (rtcSyncedThisSession) return;
  if (static_cast<uint32_t>(now - lastRtcSyncPollMs) <
      board::rtcSyncPollIntervalMs) {
    return;
  }
  lastRtcSyncPollMs = now;
  const int64_t epoch = static_cast<int64_t>(time(nullptr));
  if (epoch <= studio::bm8563::kMinValidEpoch) return;
  if (rtcSeededOnBoot && sntp_get_sync_status() != SNTP_SYNC_STATUS_COMPLETED) {
    return;
  }
  uint8_t regs[7] = {};
  if (!studio::bm8563::encodeEpoch(epoch, regs)) return;
  // Clear Control_status_1 STOP bit and write 0x02..0x08 in one burst.
  // Fail silently if the RTC is absent or NACKs.
  rtcSyncedThisSession = true;
  i2cWrite8(board::rtcAddr, 0x00, 0x00);
  if (i2cWriteBytes(board::rtcAddr, 0x02, regs, sizeof(regs))) {
    DEBUG_PORT.printf("rtc event=synced epoch=%lld\n",
                      static_cast<long long>(epoch));
  }
}

bool mapTouchPoint(uint16_t rawX, uint16_t rawY, uint16_t& x, uint16_t& y) {
  if ((rawX == 0 && rawY == 0) || rawX >= board::screenWidth || rawY >= board::screenHeight) {
    return false;
  }
  if (board::touchSwapXy) {
    const uint16_t temp = rawX;
    rawX = rawY;
    rawY = temp;
  }
  if (board::touchInvertX) {
    rawX = board::screenWidth - 1 - rawX;
  }
  if (board::touchInvertY) {
    rawY = board::screenHeight - 1 - rawY;
  }
  x = rawX;
  y = rawY;
  return true;
}

bool readTouchPoint(uint16_t& x, uint16_t& y) {
  uint16_t rawX = 0;
  uint16_t rawY = 0;
  if (!readTouchRaw(rawX, rawY)) {
    return false;
  }
  return mapTouchPoint(rawX, rawY, x, y);
}

void lvFlush(lv_disp_drv_t* disp, const lv_area_t* area, lv_color_t* colorP) {
  const int32_t width = area->x2 - area->x1 + 1;
  const int32_t height = area->y2 - area->y1 + 1;
#if DISPLAY_FLUSH_SWAP565
  display.pushImageDMA(area->x1, area->y1, width, height,
                       reinterpret_cast<lgfx::swap565_t*>(&colorP->full));
#else
  display.pushImageDMA(area->x1, area->y1, width, height,
                       reinterpret_cast<lgfx::rgb565_t*>(&colorP->full));
#endif
  lv_disp_flush_ready(disp);
}

void lvTouchRead(lv_indev_drv_t*, lv_indev_data_t* data) {
  static uint16_t lastX = board::screenWidth / 2;
  static uint16_t lastY = board::screenHeight / 2;
  uint16_t x = 0;
  uint16_t y = 0;

  const uint32_t now = millis();
  const bool contact = touchPresent && readTouchPoint(x, y);
  const studio::ScreenAutoOff::InputResult input =
      screenAutoOff.onTouch(now, contact);
  if (input.wokeScreen) {
    setBacklight(true);
    firmware_update::service().noteUserActivity();
  }
  if (contact && !input.swallowInput) {
    firmware_update::service().noteUserActivity();
    lastX = x;
    lastY = y;
    data->state = LV_INDEV_STATE_PR;
  } else {
    data->state = LV_INDEV_STATE_REL;
  }
  data->point.x = lastX;
  data->point.y = lastY;
}

void lvTouchFeedback(lv_indev_drv_t*, uint8_t eventCode) {
  if (eventCode == LV_EVENT_CLICKED) {
    haptic_feedback::request(haptic_feedback::Pattern::Press);
  }
}

void handleShortPress() {
  haptic_feedback::request(haptic_feedback::Pattern::Press);
  ui::handleShortPress();
}

void handleLongPress() {
  if (ui::handleLongPress()) {
    haptic_feedback::request(haptic_feedback::Pattern::Back);
  }
}

void handleHomePress() {
  if (ui::handleLongPressToHome()) {
    haptic_feedback::request(haptic_feedback::Pattern::Back);
  }
}

void pollButton() {
  static bool bootGuardInitialized = false;
  static bool waitingForBootRelease = false;
  static bool lastRawPressed = false;
  static bool stablePressed = false;
  static bool longPressHandled = false;
  static bool homePressHandled = false;
  static uint32_t lastChangeMs = 0;
  static uint32_t pressStartedMs = 0;

  const bool rawPressed = digitalRead(board::button) == LOW;
  const uint32_t now = millis();

  // If the physical button is already held at power-on, wait for a debounced
  // release before dispatching any press or long-press event.
  if (!bootGuardInitialized) {
    bootGuardInitialized = true;
    if (rawPressed) {
      waitingForBootRelease = true;
      lastRawPressed = true;
      stablePressed = true;
      lastChangeMs = now;
      return;
    }
  }
  if (waitingForBootRelease) {
    if (rawPressed != lastRawPressed) {
      lastRawPressed = rawPressed;
      lastChangeMs = now;
    }
    if (!rawPressed && (now - lastChangeMs) >= board::buttonDebounceMs) {
      waitingForBootRelease = false;
      stablePressed = false;
    }
    return;
  }

  if (rawPressed != lastRawPressed) {
    lastRawPressed = rawPressed;
    lastChangeMs = now;
  }

  if (rawPressed && stablePressed && !screenAutoOff.swallowingButton()) {
    if (!longPressHandled &&
        (now - pressStartedMs) >= board::buttonLongPressMs) {
      longPressHandled = true;
      handleLongPress();
    } else if (longPressHandled && !homePressHandled &&
               (now - pressStartedMs) >= board::buttonHomePressMs) {
      homePressHandled = true;
      handleHomePress();
    }
  }

  if ((now - lastChangeMs) < board::buttonDebounceMs || rawPressed == stablePressed) {
    return;
  }

  stablePressed = rawPressed;
  if (stablePressed) {
    const studio::ScreenAutoOff::InputResult input =
        screenAutoOff.onButtonPress(now);
    if (input.wokeScreen) {
      setBacklight(true);
    }
    firmware_update::service().noteUserActivity();
    if (input.swallowInput) {
      pressStartedMs = 0;
      longPressHandled = true;
      homePressHandled = true;
    } else {
      pressStartedMs = now;
      longPressHandled = false;
      homePressHandled = false;
    }
  } else {
    const bool swallowed = screenAutoOff.swallowingButton();
    screenAutoOff.onButtonRelease(now);
    pressStartedMs = 0;
    if (!swallowed && !longPressHandled) {
      handleShortPress();
    }
    longPressHandled = false;
    homePressHandled = false;
  }
}

void setupLvgl() {
  lv_init();
  lv_disp_draw_buf_init(&drawBuf, lvBuf1, lvBuf2, board::screenWidth * board::drawBufferRows);

  lv_disp_drv_init(&dispDrv);
  dispDrv.hor_res = board::screenWidth;
  dispDrv.ver_res = board::screenHeight;
  dispDrv.flush_cb = lvFlush;
  dispDrv.draw_buf = &drawBuf;
  lv_disp_drv_register(&dispDrv);

  // Always register the touch input driver so a lazy periodic re-probe brings
  // touch online cleanly even if CST816D missed its initial boot probe.
  lv_indev_drv_init(&touchDrv);
  touchDrv.type = LV_INDEV_TYPE_POINTER;
  touchDrv.read_cb = lvTouchRead;
  touchDrv.feedback_cb = lvTouchFeedback;
  lv_indev_drv_register(&touchDrv);
}

lv_obj_t* earlyRecoveryScreen = nullptr;
lv_obj_t* earlyRecoveryStatus = nullptr;
lv_obj_t* earlyRecoveryProgress = nullptr;
uint32_t earlyRecoveryUiTickMs = 0;
firmware_update::Status earlyRecoveryLastStatus = firmware_update::Status::Idle;
uint8_t earlyRecoveryLastProgress = 0xff;
bool earlyRecoveryStatusShown = false;

void showEarlyRecoveryStatus(const firmware_update::Snapshot& status) {
  const uint32_t now = millis();
  if (earlyRecoveryUiTickMs == 0) earlyRecoveryUiTickMs = now;
  lv_tick_inc(now - earlyRecoveryUiTickMs);
  earlyRecoveryUiTickMs = now;

  if (earlyRecoveryScreen == nullptr) {
    earlyRecoveryScreen = lv_obj_create(lv_scr_act());
    lv_obj_set_size(earlyRecoveryScreen, 238, 238);
    lv_obj_center(earlyRecoveryScreen);
    lv_obj_set_style_radius(earlyRecoveryScreen, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(earlyRecoveryScreen, lv_color_hex(0x080B0F), 0);
    lv_obj_set_style_border_color(earlyRecoveryScreen, lv_color_hex(0xFF9F1C), 0);
    lv_obj_set_style_border_width(earlyRecoveryScreen, 2, 0);
    lv_obj_set_style_pad_all(earlyRecoveryScreen, 0, 0);
    lv_obj_clear_flag(earlyRecoveryScreen, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* title = lv_label_create(earlyRecoveryScreen);
    lv_label_set_text(title, "PREPARING UPDATE");
    lv_obj_set_style_text_font(title, UI_FONT_16, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0xFFB347), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 55);

    earlyRecoveryStatus = lv_label_create(earlyRecoveryScreen);
    lv_obj_set_width(earlyRecoveryStatus, 176);
    lv_obj_set_style_text_align(earlyRecoveryStatus, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(earlyRecoveryStatus, UI_FONT_14, 0);
    lv_obj_set_style_text_color(earlyRecoveryStatus, lv_color_hex(0xF5F7FA), 0);
    lv_obj_align(earlyRecoveryStatus, LV_ALIGN_TOP_MID, 0, 91);

    earlyRecoveryProgress = lv_bar_create(earlyRecoveryScreen);
    lv_obj_set_size(earlyRecoveryProgress, 150, 8);
    lv_obj_align(earlyRecoveryProgress, LV_ALIGN_TOP_MID, 0, 133);
    lv_bar_set_range(earlyRecoveryProgress, 0, 100);
    lv_obj_set_style_bg_color(earlyRecoveryProgress, lv_color_hex(0x252B33), 0);
    lv_obj_set_style_bg_color(earlyRecoveryProgress, lv_color_hex(0xFF7A00),
                              LV_PART_INDICATOR);

    lv_obj_t* detail = lv_label_create(earlyRecoveryScreen);
    lv_label_set_text(detail, "Keep USB power connected");
    lv_obj_set_style_text_font(detail, UI_FONT_12, 0);
    lv_obj_set_style_text_color(detail, lv_color_hex(0xAAB2BD), 0);
    lv_obj_align(detail, LV_ALIGN_TOP_MID, 0, 157);
  }

  if (!earlyRecoveryStatusShown || status.status != earlyRecoveryLastStatus ||
      status.progressPercent != earlyRecoveryLastProgress) {
    char message[48];
    if (status.status == firmware_update::Status::Downloading) {
      std::snprintf(message, sizeof(message), "Updating recovery\n%u%%",
                    status.progressPercent);
    } else if (status.status == firmware_update::Status::Failed) {
      std::snprintf(message, sizeof(message),
                    "Update paused\nReturning to firmware");
    } else {
      std::snprintf(message, sizeof(message), "Connecting to Wi-Fi");
    }
    lv_label_set_text(earlyRecoveryStatus, message);
    lv_bar_set_value(earlyRecoveryProgress, status.progressPercent, LV_ANIM_OFF);
    earlyRecoveryLastStatus = status.status;
    earlyRecoveryLastProgress = status.progressPercent;
    earlyRecoveryStatusShown = true;
  }
  lv_timer_handler();
  if (!backlightOn) {
    display.waitDMA();
    setBacklight(true);
  }
}

void setup() {
  DEBUG_PORT.begin(115200);

  pinMode(board::button, INPUT_PULLUP);
  Wire.begin(board::i2cSda, board::i2cScl, board::i2cFreq);
  Wire.setTimeOut(board::i2cTimeoutMs);
  initIoExpander();
  haptic_feedback::begin(setHapticMotor);
  seedTimeFromRtc();
  if (std::strcmp(build_info::kReleaseChannel, "local") == 0) {
    scanI2cBus();
  }

  display.init();
  display.initDMA();
  display.startWrite();
  display.setColor(0, 0, 0);
  display.setRotation(0);
  display.fillScreen(TFT_BLACK);

  touchPresent = initTouch();
  lastTouchReprobeMs = millis();
  setupLvgl();

  // A journaled recovery replacement runs with only display, touch, LVGL, and
  // this bounded progress screen initialized. BLE, devices, scenes, Portal,
  // Home, and the rest of the UI remain dormant so TLS and flash verification
  // retain a large contiguous heap. Recovery is selected only after its image
  // verifies; a recoverable failure falls through to the normal firmware UI.
  firmware_update::service().runEarlyRecoveryUpdate(showEarlyRecoveryStatus);
  if (earlyRecoveryScreen != nullptr) {
    lv_obj_del(earlyRecoveryScreen);
    earlyRecoveryScreen = nullptr;
    earlyRecoveryStatus = nullptr;
    earlyRecoveryProgress = nullptr;
    earlyRecoveryStatusShown = false;
  }

  // Enable Task Watchdog on loopTask after early recovery handoff; normal
  // runtime offloads blocking DNS/TLS/HTTP/STA connects off loop().
  enableTaskWatchdog();

  studio::devices().begin();
  studio::scenes().begin();

  // Detect fault resets and interrupted mid-shoot scenes persisted in
  // RTC-noinit RAM, logging clearly and caching a concise boot notice for UI.
  studio::SceneExecutionJournal recoveredJournal;
  const bool hadArmedScene =
      studio::SceneRunner::readRecoveredJournal(recoveredJournal);
  const studio::ResetReason resetReason = studio::systemResetReason();
  const char* recoveredSceneName = nullptr;
  if (hadArmedScene) {
    const studio::SceneRecord* scene =
        studio::scenes().find(recoveredJournal.sceneId);
    if (scene != nullptr && scene->name[0] != '\0') {
      recoveredSceneName = scene->name;
    }
    studio::SceneRunner::clearJournal();
    DEBUG_PORT.printf(
        "boot event=recovered_armed_scene reset=%s fault=%u scene_id=%lu "
        "scene=%s started_mask=0x%lx\n",
        studio::resetReasonLabel(resetReason),
        studio::resetReasonIsFault(resetReason) ? 1u : 0u,
        static_cast<unsigned long>(recoveredJournal.sceneId),
        recoveredSceneName != nullptr ? recoveredSceneName : "unknown",
        static_cast<unsigned long>(recoveredJournal.startedStepMask));
  }
  char notice[96] = "";
  if (studio::formatBootNotice(resetReason, hadArmedScene, recoveredSceneName,
                               notice, sizeof(notice))) {
    studio::setBootNotice(notice);
    DEBUG_PORT.printf("boot event=notice reset=%s text=%s\n",
                      studio::resetReasonLabel(resetReason), notice);
  }

  // Mixed sequences may start Home Assistant's Wi-Fi while BLE peripherals
  // are still waking, but only after the BLE runtime holds its contiguous
  // initialization allocation and with headroom for the Wi-Fi driver's RX
  // buffers plus the WebSocket client (measured: two BLE links plus Wi-Fi
  // left ~33 KB free / 15 KB largest block).
  studio::scenes().setEarlyNetworkPolicy([]() {
#if CONFIG_BLE_RUNTIME_ENABLED
    if (!studio::ble::bleCentral().begun() ||
        !studio::ble::bleCentral().radioActive()) {
      return false;
    }
#endif
    const studio::SystemInfo info = studio::systemInfo();
    return info.freeHeap >= 56000 && info.largestFreeBlock >= 40000;
  });
  wifi_configuration::service().begin();
  ui::init();
  const char* bootNoticeText = pendingBootNotice();
  if (bootNoticeText != nullptr && bootNoticeText[0] != '\0') {
    ui::showBootNotice(bootNoticeText);
  }
  // Paint Home before turning on the backlight or starting the updater's
  // boot grace period, eliminating any uninitialized GRAM flash.
  lv_timer_handler();
  display.waitDMA();
  if (!backlightOn) {
    setBacklight(true);
  }
  screenAutoOff.reset(millis());
  firmware_update::service().begin();
  feedTaskWatchdog();
  const studio::SystemInfo bootInfo = studio::systemInfo();
  logRuntimeStats("boot", &bootInfo);
}

void loop() {
  static uint32_t lastTickMs = millis();
  static uint32_t lastStatsMs = millis();
  static studio::LinkState lastLink = currentLink();
  const uint32_t now = millis();
  feedTaskWatchdog();
  lv_tick_inc(now - lastTickMs);
  lastTickMs = now;

#if CONFIG_BLE_RUNTIME_ENABLED
  studio::ble::loopBleRuntime(now);
#endif
  studio::devices().loop(now);
  studio::scenes().loop(now);
  pollDebugSerial();
  pollDebugDeviceCommand();
  portal::loop();
  firmware_update::service().setRuntimeIdle(
      !portal::active() && !studio::scenes().busy() &&
          studio::devices().activeCount() == 0 &&
          !wifi_configuration::service().active(),
      ui::showingHome());
  firmware_update::service().loop();
  wifi_configuration::service().loop();
  studio::wifiArbiter().loop(now);
  pollTouchReprobe(now);
  pollRtcSync(now);
  const studio::LinkState link = currentLink();
  if (link != lastLink) {
    lastLink = link;
    logRuntimeStats("link_change");
  }
  if (now - lastStatsMs >= 30000) {
    lastStatsMs = now;
    logRuntimeStats("periodic");
  }
  haptic_feedback::loop(now);
  pollButton();
  if (screenAutoOff.tick(now, studio::panelSettings().get().screenAutoOffSec)) {
    setBacklight(!screenAutoOff.screenOff());
  }
  ui::tick();

  lv_timer_handler();
  feedTaskWatchdog();
  delay(1);
}
