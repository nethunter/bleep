#pragma once

#include <cstdint>

namespace studio {

enum class WifiOwner : uint8_t {
  FirmwareUpdate = 0,
  WifiConfig = 1,
  Portal = 2,
  HomeAssistant = 3,
};

enum class WifiModeRequest : uint8_t {
  Station = 0,
  ApStation = 1,
};

// Host-testable ref-counted Wi-Fi ownership and two-phase teardown state
// machine. Guarantees Wi-Fi is never powered off while any owner still holds
// a lease, cancels pending teardown when a new owner acquires during the
// 250 ms settle window, and tracks whether AP+STA mode is needed.
class WifiArbiterState {
 public:
  static constexpr uint32_t kShutdownSettleMs = 250;
  static constexpr uint32_t kShutdownTimeoutMs = 2000;

  enum class Action : uint8_t {
    None = 0,
    BeginTeardown = 1,
    PowerOffRadio = 2,
  };

  static constexpr uint8_t ownerBit(WifiOwner owner) {
    return static_cast<uint8_t>(1U << static_cast<uint8_t>(owner));
  }

  void acquire(WifiOwner owner, WifiModeRequest mode = WifiModeRequest::Station) {
    const uint8_t bit = ownerBit(owner);
    ownerMask_ |= bit;
    if (mode == WifiModeRequest::ApStation) {
      apOwnerMask_ |= bit;
    } else {
      apOwnerMask_ &= static_cast<uint8_t>(~bit);
    }
    // Re-acquiring during the settle window cancels the pending WIFI_OFF so
    // an incoming owner (e.g. Home Assistant) never has the radio yanked out
    // from under it.
    shutdownPending_ = false;
  }

  bool setMode(WifiOwner owner, WifiModeRequest mode) {
    const uint8_t bit = ownerBit(owner);
    if ((ownerMask_ & bit) == 0) return false;
    if (mode == WifiModeRequest::ApStation) {
      apOwnerMask_ |= bit;
    } else {
      apOwnerMask_ &= static_cast<uint8_t>(~bit);
    }
    return true;
  }

  Action release(WifiOwner owner, uint32_t nowMs) {
    const uint8_t bit = ownerBit(owner);
    if ((ownerMask_ & bit) == 0) return Action::None;
    ownerMask_ &= static_cast<uint8_t>(~bit);
    apOwnerMask_ &= static_cast<uint8_t>(~bit);
    if (ownerMask_ != 0) return Action::None;
    shutdownPending_ = true;
    shutdownStartedMs_ = nowMs;
    return Action::BeginTeardown;
  }

  Action tick(uint32_t nowMs, bool stationConnected) {
    if (!shutdownPending_) return Action::None;
    if (ownerMask_ != 0) {
      shutdownPending_ = false;
      return Action::None;
    }
    const uint32_t elapsed = nowMs - shutdownStartedMs_;
    if (elapsed < kShutdownSettleMs) return Action::None;
    if (stationConnected && elapsed < kShutdownTimeoutMs) return Action::None;
    shutdownPending_ = false;
    return Action::PowerOffRadio;
  }

  void forceClearedForRestart() {
    ownerMask_ = 0;
    apOwnerMask_ = 0;
    shutdownPending_ = false;
    shutdownStartedMs_ = 0;
  }

  bool hasOwner(WifiOwner owner) const {
    return (ownerMask_ & ownerBit(owner)) != 0;
  }

  bool hasOtherOwner(WifiOwner owner) const {
    return (ownerMask_ & static_cast<uint8_t>(~ownerBit(owner))) != 0;
  }

  bool hasAnyOwner() const { return ownerMask_ != 0; }

  uint8_t ownerCount() const {
    uint8_t count = 0;
    uint8_t mask = ownerMask_;
    while (mask != 0) {
      count += static_cast<uint8_t>(mask & 1U);
      mask >>= 1U;
    }
    return count;
  }

  WifiModeRequest effectiveMode() const {
    return apOwnerMask_ != 0 ? WifiModeRequest::ApStation
                             : WifiModeRequest::Station;
  }

  bool shutdownPending() const { return shutdownPending_; }
  uint32_t shutdownStartedMs() const { return shutdownStartedMs_; }

 private:
  uint8_t ownerMask_ = 0;
  uint8_t apOwnerMask_ = 0;
  bool shutdownPending_ = false;
  uint32_t shutdownStartedMs_ = 0;
};

#if !defined(UI_SIMULATOR) && !defined(WIFI_CONFIGURATION_NATIVE)

class WifiArbiter {
 public:
  bool acquire(WifiOwner owner, WifiModeRequest mode = WifiModeRequest::Station);
  bool setMode(WifiOwner owner, WifiModeRequest mode);
  void release(WifiOwner owner);
  void loop(uint32_t nowMs);
  void prepareForRestart();

  bool hasOwner(WifiOwner owner) const { return state_.hasOwner(owner); }
  bool hasOtherOwner(WifiOwner owner) const {
    return state_.hasOtherOwner(owner);
  }
  bool hasAnyOwner() const { return state_.hasAnyOwner(); }
  uint8_t ownerCount() const { return state_.ownerCount(); }
  bool shutdownPending() const { return state_.shutdownPending(); }
  bool radioOff() const;
  const WifiArbiterState& state() const { return state_; }

 private:
  bool applyEffectiveMode();

  WifiArbiterState state_;
};

WifiArbiter& wifiArbiter();

#endif

}  // namespace studio
