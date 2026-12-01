#pragma once

#include <cstddef>
#include <cstdint>

namespace studio {

enum class ResetReason : uint8_t {
  Unknown = 0,
  PowerOn = 1,
  External = 2,
  Software = 3,
  Panic = 4,
  IntWatchdog = 5,
  TaskWatchdog = 6,
  OtherWatchdog = 7,
  DeepSleep = 8,
  Brownout = 9,
  Sdio = 10,
};

const char* resetReasonLabel(ResetReason reason);
bool resetReasonIsFault(ResetReason reason);
ResetReason systemResetReason();

struct SystemInfo {
  constexpr SystemInfo(uint32_t free = 0, uint32_t minimum = 0,
                       uint32_t largest = 0, size_t bleGroups = 0,
                       const char* wifi = "Off",
                       const char* reset = "Power-on",
                       bool faultReset = false, uint32_t nvsUsed = 0,
                       uint32_t nvsFree = 0, uint32_t nvsTotal = 0)
      : freeHeap(free),
        minimumFreeHeap(minimum),
        largestFreeBlock(largest),
        activeBleGroups(bleGroups),
        wifiState(wifi),
        resetReason(reset),
        resetWasFault(faultReset),
        nvsUsedEntries(nvsUsed),
        nvsFreeEntries(nvsFree),
        nvsTotalEntries(nvsTotal) {}

  uint32_t freeHeap = 0;
  uint32_t minimumFreeHeap = 0;
  uint32_t largestFreeBlock = 0;
  size_t activeBleGroups = 0;
  const char* wifiState = "Off";
  const char* resetReason = "Power-on";
  bool resetWasFault = false;
  uint32_t nvsUsedEntries = 0;
  uint32_t nvsFreeEntries = 0;
  uint32_t nvsTotalEntries = 0;
};

SystemInfo systemInfo();

// Formats a concise user-facing boot notice when a fault reset (brownout,
// watchdog, panic) or an interrupted mid-shoot armed scene was recovered.
// Returns true if a notice was written to out, false for a clean boot.
bool formatBootNotice(ResetReason reason, bool sceneWasArmed,
                      const char* sceneName, char* out, size_t capacity);

// Stores/retrieves the startup boot notice populated by main.cpp so UI code
// can present ui::showBootNotice(studio::bootNotice()) cleanly.
void setBootNotice(const char* text);
const char* bootNotice();

namespace bm8563 {

// 2025-01-01 00:00:00 UTC: minimum plausible wall-clock epoch accepted from
// BM8563 or synced back to it.
constexpr int64_t kMinValidEpoch = 1735689600LL;
constexpr int kMinValidYear = 2025;
constexpr int kMaxValidYear = 2099;

// Decodes the 7 consecutive BM8563 time registers (0x02..0x08) into a UTC
// Unix epoch. Returns false if the VL (voltage-low) integrity bit is set,
// any BCD digit or calendar date is invalid, or the year is below 2025.
bool decodeRegisters(const uint8_t regs[7], int64_t& outEpoch);

// Encodes a UTC Unix epoch (>= 2025-01-01 and <= 2099-12-31) into the 7
// consecutive BM8563 time registers (0x02..0x08) with VL=0 and C=0.
bool encodeEpoch(int64_t epoch, uint8_t regs[7]);

}  // namespace bm8563

// Opt-in backlight inactivity state machine (ADR-025 default = Always On when
// screenAutoOffSec == 0). Turning the screen off keeps radios and active scenes
// running; the first touch or button press wakes the display and is swallowed
// until released so waking a dark panel can never stop a rolling take.
class ScreenAutoOff {
 public:
  void reset(uint32_t nowMs);
  bool screenOff() const { return screenOff_; }
  bool swallowingTouch() const { return swallowTouchUntilRelease_; }
  bool swallowingButton() const { return swallowButtonUntilRelease_; }

  // Advances inactivity timeout. Returns true if desired backlight state
  // changed; inspect screenOff() for the new state.
  bool tick(uint32_t nowMs, uint16_t timeoutSec);

  struct InputResult {
    bool wokeScreen = false;
    bool swallowInput = false;
  };

  // Processes a sampled touch contact (pressed = finger currently down).
  InputResult onTouch(uint32_t nowMs, bool pressed);

  // Processes a debounced physical button press/release edge.
  InputResult onButtonPress(uint32_t nowMs);
  void onButtonRelease(uint32_t nowMs);

 private:
  uint32_t lastActivityMs_ = 0;
  bool screenOff_ = false;
  bool swallowTouchUntilRelease_ = false;
  bool swallowButtonUntilRelease_ = false;
};

}  // namespace studio
