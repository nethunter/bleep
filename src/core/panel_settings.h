#pragma once

#include <cstdint>

#include "core/config_store.h"

namespace studio {

enum class FirmwareUpdateChannel : uint8_t { Stable = 0, Development = 1 };

struct PanelSettings {
  bool hapticEnabled = true;
  FirmwareUpdateChannel firmwareUpdateChannel = FirmwareUpdateChannel::Stable;
  bool autoUpdateCheck = true;
  bool cutGuard = false;
  uint16_t screenAutoOffSec = 0;
};

class PanelSettingsStore {
 public:
  explicit PanelSettingsStore(IConfigBackend& backend) : backend_(backend) {}

  ConfigLoadStatus load(PanelSettings& settings);
  bool save(const PanelSettings& settings);

 private:
  IConfigBackend& backend_;
};

class PanelSettingsService {
 public:
  explicit PanelSettingsService(IConfigBackend& backend) : store_(backend) {}

  bool begin();
  const PanelSettings& get() const { return settings_; }
  bool setHapticEnabled(bool enabled);
  bool setFirmwareUpdateChannel(FirmwareUpdateChannel channel);
  bool setAutoUpdateCheck(bool enabled);
  bool setCutGuard(bool enabled);
  bool setScreenAutoOffSec(uint16_t seconds);

 private:
  PanelSettingsStore store_;
  PanelSettings settings_;
  bool begun_ = false;
};

PanelSettingsService& panelSettings();

}  // namespace studio
