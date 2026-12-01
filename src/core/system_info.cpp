#include "core/system_info.h"

#include <cstdio>
#include <cstring>

namespace studio {
namespace {

char gBootNotice[96] = "";

bool decodeBcd(uint8_t value, uint8_t& out) {
  const uint8_t hi = (value >> 4) & 0x0FU;
  const uint8_t lo = value & 0x0FU;
  if (hi > 9U || lo > 9U) return false;
  out = static_cast<uint8_t>(hi * 10U + lo);
  return true;
}

uint8_t encodeBcd(uint8_t value) {
  return static_cast<uint8_t>(((value / 10U) << 4) | (value % 10U));
}

bool isLeapYear(int year) {
  return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

uint8_t daysInMonth(int year, uint8_t month) {
  static constexpr uint8_t kDays[12] = {31, 28, 31, 30, 31, 30,
                                        31, 31, 30, 31, 30, 31};
  if (month < 1U || month > 12U) return 0;
  if (month == 2U && isLeapYear(year)) return 29;
  return kDays[month - 1U];
}

// Exact proleptic Gregorian days since 1970-01-01 (Howard Hinnant).
int64_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= (m <= 2U) ? 1 : 0;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153U * (m + (m > 2U ? -3U : 9U)) + 2U) / 5U + d - 1U;
  const unsigned doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;
  return static_cast<int64_t>(era) * 146097LL + static_cast<int64_t>(doe) -
         719468LL;
}

void civilFromDays(int64_t z, int& y, unsigned& m, unsigned& d) {
  z += 719468LL;
  const int64_t era = (z >= 0 ? z : z - 146096LL) / 146097LL;
  const unsigned doe = static_cast<unsigned>(z - era * 146097LL);
  const unsigned yoe =
      (doe - doe / 1460U + doe / 36524U - doe / 146096U) / 365U;
  y = static_cast<int>(yoe) + static_cast<int>(era) * 400;
  const unsigned doy = doe - (365U * yoe + yoe / 4U - yoe / 100U);
  const unsigned mp = (5U * doy + 2U) / 153U;
  d = doy - (153U * mp + 2U) / 5U + 1U;
  m = mp + (mp < 10U ? 3U : -9U);
  y += (m <= 2U) ? 1 : 0;
}

}  // namespace

const char* resetReasonLabel(ResetReason reason) {
  switch (reason) {
    case ResetReason::PowerOn: return "Power-on";
    case ResetReason::External: return "External";
    case ResetReason::Software: return "Software";
    case ResetReason::Panic: return "Panic";
    case ResetReason::IntWatchdog:
    case ResetReason::TaskWatchdog:
    case ResetReason::OtherWatchdog: return "Watchdog";
    case ResetReason::DeepSleep: return "Deep sleep";
    case ResetReason::Brownout: return "Brownout";
    case ResetReason::Sdio: return "SDIO";
    case ResetReason::Unknown:
    default: return "Unknown";
  }
}

bool resetReasonIsFault(ResetReason reason) {
  switch (reason) {
    case ResetReason::Panic:
    case ResetReason::IntWatchdog:
    case ResetReason::TaskWatchdog:
    case ResetReason::OtherWatchdog:
    case ResetReason::Brownout:
      return true;
    default:
      return false;
  }
}

bool formatBootNotice(ResetReason reason, bool sceneWasArmed,
                      const char* sceneName, char* out, size_t capacity) {
  if (out == nullptr || capacity == 0) return false;
  out[0] = '\0';

  const bool fault = resetReasonIsFault(reason);
  const bool hasName = sceneName != nullptr && sceneName[0] != '\0';
  if (sceneWasArmed) {
    const char* cause = fault ? resetReasonLabel(reason) : "Reset";
    if (hasName) {
      std::snprintf(out, capacity, "%s during %.28s\nCheck cameras", cause,
                    sceneName);
    } else {
      std::snprintf(out, capacity, "%s while armed\nCheck cameras", cause);
    }
    return true;
  }
  if (!fault) return false;
  if (reason == ResetReason::Brownout) {
    std::snprintf(out, capacity, "Low power reset\nCheck battery");
  } else if (reason == ResetReason::Panic) {
    std::snprintf(out, capacity, "Unexpected reset\nRecovered safely");
  } else {
    std::snprintf(out, capacity, "Watchdog reset\nRecovered safely");
  }
  return true;
}

void setBootNotice(const char* text) {
  if (text == nullptr || text[0] == '\0') {
    gBootNotice[0] = '\0';
    return;
  }
  std::snprintf(gBootNotice, sizeof(gBootNotice), "%s", text);
}

const char* bootNotice() { return gBootNotice; }

namespace bm8563 {

bool decodeRegisters(const uint8_t regs[7], int64_t& outEpoch) {
  if (regs == nullptr) return false;
  // Bit 7 of register 0x02 is VL (voltage low / clock integrity lost).
  if ((regs[0] & 0x80U) != 0U) return false;

  uint8_t sec = 0;
  uint8_t min = 0;
  uint8_t hour = 0;
  uint8_t day = 0;
  uint8_t month = 0;
  uint8_t yearOffset = 0;
  if (!decodeBcd(regs[0] & 0x7FU, sec) || !decodeBcd(regs[1] & 0x7FU, min) ||
      !decodeBcd(regs[2] & 0x3FU, hour) || !decodeBcd(regs[3] & 0x3FU, day) ||
      !decodeBcd(regs[5] & 0x1FU, month) || !decodeBcd(regs[6], yearOffset)) {
    return false;
  }
  if (sec > 59U || min > 59U || hour > 23U || month < 1U || month > 12U) {
    return false;
  }
  const bool century1900 = (regs[5] & 0x80U) != 0U;
  const int year = (century1900 ? 1900 : 2000) + static_cast<int>(yearOffset);
  if (year < kMinValidYear || year > kMaxValidYear) return false;
  if (day < 1U || day > daysInMonth(year, month)) return false;

  const int64_t days = daysFromCivil(year, month, day);
  const int64_t epoch = days * 86400LL + static_cast<int64_t>(hour) * 3600LL +
                        static_cast<int64_t>(min) * 60LL +
                        static_cast<int64_t>(sec);
  if (epoch < kMinValidEpoch) return false;
  outEpoch = epoch;
  return true;
}

bool encodeEpoch(int64_t epoch, uint8_t regs[7]) {
  if (regs == nullptr || epoch < kMinValidEpoch) return false;
  const int64_t days = epoch / 86400LL;
  const int64_t rem = epoch % 86400LL;
  int year = 0;
  unsigned month = 0;
  unsigned day = 0;
  civilFromDays(days, year, month, day);
  if (year < kMinValidYear || year > kMaxValidYear) return false;

  const uint8_t hour = static_cast<uint8_t>(rem / 3600LL);
  const uint8_t min = static_cast<uint8_t>((rem % 3600LL) / 60LL);
  const uint8_t sec = static_cast<uint8_t>(rem % 60LL);
  // 1970-01-01 was Thursday (4); BM8563 weekday is 0 = Sunday .. 6 = Saturday.
  const uint8_t weekday = static_cast<uint8_t>((days + 4LL) % 7LL);

  regs[0] = encodeBcd(sec);  // VL = 0
  regs[1] = encodeBcd(min);
  regs[2] = encodeBcd(hour);
  regs[3] = encodeBcd(static_cast<uint8_t>(day));
  regs[4] = weekday & 0x07U;
  regs[5] = encodeBcd(static_cast<uint8_t>(month));  // Century bit C = 0
  regs[6] = encodeBcd(static_cast<uint8_t>(year - 2000));
  return true;
}

}  // namespace bm8563

void ScreenAutoOff::reset(uint32_t nowMs) {
  lastActivityMs_ = nowMs;
  screenOff_ = false;
  swallowTouchUntilRelease_ = false;
  swallowButtonUntilRelease_ = false;
}

bool ScreenAutoOff::tick(uint32_t nowMs, uint16_t timeoutSec) {
  if (timeoutSec == 0U) {
    if (screenOff_) {
      screenOff_ = false;
      lastActivityMs_ = nowMs;
      return true;
    }
    return false;
  }
  if (screenOff_) return false;
  const uint32_t timeoutMs = static_cast<uint32_t>(timeoutSec) * 1000U;
  if (static_cast<uint32_t>(nowMs - lastActivityMs_) >= timeoutMs) {
    screenOff_ = true;
    return true;
  }
  return false;
}

ScreenAutoOff::InputResult ScreenAutoOff::onTouch(uint32_t nowMs,
                                                  bool pressed) {
  InputResult result;
  if (!pressed) {
    swallowTouchUntilRelease_ = false;
    return result;
  }
  lastActivityMs_ = nowMs;
  if (screenOff_) {
    screenOff_ = false;
    swallowTouchUntilRelease_ = true;
    result.wokeScreen = true;
    result.swallowInput = true;
    return result;
  }
  if (swallowTouchUntilRelease_) {
    result.swallowInput = true;
  }
  return result;
}

ScreenAutoOff::InputResult ScreenAutoOff::onButtonPress(uint32_t nowMs) {
  InputResult result;
  lastActivityMs_ = nowMs;
  if (screenOff_) {
    screenOff_ = false;
    swallowButtonUntilRelease_ = true;
    result.wokeScreen = true;
    result.swallowInput = true;
    return result;
  }
  if (swallowButtonUntilRelease_) {
    result.swallowInput = true;
  }
  return result;
}

void ScreenAutoOff::onButtonRelease(uint32_t nowMs) {
  lastActivityMs_ = nowMs;
  swallowButtonUntilRelease_ = false;
}

}  // namespace studio

#if defined(UI_SIMULATOR)

#include "core/device_manager.h"
#include "portal_service.h"

namespace studio {

ResetReason systemResetReason() { return ResetReason::PowerOn; }

SystemInfo systemInfo() {
  return {102400,
          82176,
          65536,
          devices().bleSlotCount(),
          portal::active() ? "Portal" : "Off",
          resetReasonLabel(ResetReason::PowerOn),
          resetReasonIsFault(ResetReason::PowerOn),
          48,
          582,
          630};
}

}  // namespace studio

#elif defined(ESP_PLATFORM)

#include <Arduino.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <nvs.h>

#include "core/device_manager.h"
#include "portal_service.h"

namespace studio {
namespace {

ResetReason mapEspResetReason(esp_reset_reason_t raw) {
  switch (raw) {
    case ESP_RST_POWERON: return ResetReason::PowerOn;
    case ESP_RST_EXT: return ResetReason::External;
    case ESP_RST_SW: return ResetReason::Software;
    case ESP_RST_PANIC: return ResetReason::Panic;
    case ESP_RST_INT_WDT: return ResetReason::IntWatchdog;
    case ESP_RST_TASK_WDT: return ResetReason::TaskWatchdog;
    case ESP_RST_WDT: return ResetReason::OtherWatchdog;
    case ESP_RST_DEEPSLEEP: return ResetReason::DeepSleep;
    case ESP_RST_BROWNOUT: return ResetReason::Brownout;
    case ESP_RST_SDIO: return ResetReason::Sdio;
    case ESP_RST_UNKNOWN:
    default: return ResetReason::Unknown;
  }
}

ResetReason cachedResetReason() {
  static const ResetReason kReason = mapEspResetReason(esp_reset_reason());
  return kReason;
}

}  // namespace

ResetReason systemResetReason() { return cachedResetReason(); }

SystemInfo systemInfo() {
  const wifi_mode_t mode = WiFi.getMode();
  const char* wifi = mode == WIFI_MODE_NULL
                         ? "Off"
                         : portal::active() ? "Portal" : "Device runtime";
  const ResetReason reason = cachedResetReason();
  uint32_t nvsUsed = 0;
  uint32_t nvsFree = 0;
  uint32_t nvsTotal = 0;
  nvs_stats_t stats = {};
  if (nvs_get_stats(nullptr, &stats) == ESP_OK) {
    nvsUsed = static_cast<uint32_t>(stats.used_entries);
    nvsFree = static_cast<uint32_t>(stats.free_entries);
    nvsTotal = static_cast<uint32_t>(stats.total_entries);
  }
  return {static_cast<uint32_t>(ESP.getFreeHeap()),
          static_cast<uint32_t>(ESP.getMinFreeHeap()),
          static_cast<uint32_t>(
              heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)),
          devices().bleSlotCount(),
          wifi,
          resetReasonLabel(reason),
          resetReasonIsFault(reason),
          nvsUsed,
          nvsFree,
          nvsTotal};
}

}  // namespace studio

#else

namespace studio {

ResetReason systemResetReason() { return ResetReason::PowerOn; }

SystemInfo systemInfo() { return SystemInfo{}; }

}  // namespace studio

#endif
