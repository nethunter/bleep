#include "core/preferences_store.h"

#include <Preferences.h>

#include <cstring>

namespace studio {
namespace {

size_t nvsBlobSize(const char* key) {
  Preferences preferences;
  if (!preferences.begin("studio", true)) {
    return 0;
  }
  const size_t length = preferences.getBytesLength(key);
  preferences.end();
  return length;
}

IConfigBackend::ReadStatus nvsReadChecked(const char* key, uint8_t* destination,
                                          size_t capacity, size_t& outLength) {
  outLength = 0;
  Preferences preferences;
  if (!preferences.begin("studio", true)) {
    return IConfigBackend::ReadStatus::Missing;
  }
  const size_t length = preferences.getBytesLength(key);
  if (length == 0) {
    preferences.end();
    return IConfigBackend::ReadStatus::Missing;
  }
  if (length > capacity) {
    preferences.end();
    return IConfigBackend::ReadStatus::Overflow;
  }
  outLength = preferences.getBytes(key, destination, length);
  preferences.end();
  return outLength == length ? IConfigBackend::ReadStatus::Ok
                             : IConfigBackend::ReadStatus::Overflow;
}

size_t nvsRead(const char* key, uint8_t* destination, size_t capacity) {
  size_t outLength = 0;
  return nvsReadChecked(key, destination, capacity, outLength) ==
                 IConfigBackend::ReadStatus::Ok
             ? outLength
             : 0;
}

bool nvsWrite(const char* key, const uint8_t* data, size_t length) {
  Preferences preferences;
  if (!preferences.begin("studio", false)) {
    return false;
  }
  const bool written = preferences.putBytes(key, data, length) == length;
  preferences.end();
  return written;
}

}  // namespace

size_t PreferencesConfigBackend::size() const { return nvsBlobSize("devices"); }

IConfigBackend::ReadStatus PreferencesConfigBackend::readChecked(
    uint8_t* destination, size_t capacity, size_t& outLength) {
  return nvsReadChecked("devices", destination, capacity, outLength);
}

size_t PreferencesConfigBackend::read(uint8_t* destination, size_t capacity) {
  return nvsRead("devices", destination, capacity);
}

bool PreferencesConfigBackend::write(const uint8_t* data, size_t length) {
  return nvsWrite("devices", data, length);
}

size_t PreferencesScenesBackend::size() const { return nvsBlobSize("scenes"); }

IConfigBackend::ReadStatus PreferencesScenesBackend::readChecked(
    uint8_t* destination, size_t capacity, size_t& outLength) {
  return nvsReadChecked("scenes", destination, capacity, outLength);
}

size_t PreferencesScenesBackend::read(uint8_t* destination, size_t capacity) {
  return nvsRead("scenes", destination, capacity);
}

bool PreferencesScenesBackend::write(const uint8_t* data, size_t length) {
  return nvsWrite("scenes", data, length);
}

size_t PreferencesHomeAssistantBackend::size() const {
  return nvsBlobSize("ha_config");
}

IConfigBackend::ReadStatus PreferencesHomeAssistantBackend::readChecked(
    uint8_t* destination, size_t capacity, size_t& outLength) {
  return nvsReadChecked("ha_config", destination, capacity, outLength);
}

size_t PreferencesHomeAssistantBackend::read(uint8_t* destination,
                                             size_t capacity) {
  return nvsRead("ha_config", destination, capacity);
}

bool PreferencesHomeAssistantBackend::write(const uint8_t* data,
                                             size_t length) {
  return nvsWrite("ha_config", data, length);
}

size_t PreferencesPanelSettingsBackend::size() const {
  return nvsBlobSize("panel_settings");
}

IConfigBackend::ReadStatus PreferencesPanelSettingsBackend::readChecked(
    uint8_t* destination, size_t capacity, size_t& outLength) {
  return nvsReadChecked("panel_settings", destination, capacity, outLength);
}

size_t PreferencesPanelSettingsBackend::read(uint8_t* destination,
                                             size_t capacity) {
  return nvsRead("panel_settings", destination, capacity);
}

bool PreferencesPanelSettingsBackend::write(const uint8_t* data,
                                             size_t length) {
  return nvsWrite("panel_settings", data, length);
}

size_t PreferencesMeshBackend::size() const { return nvsBlobSize("mesh"); }

IConfigBackend::ReadStatus PreferencesMeshBackend::readChecked(
    uint8_t* destination, size_t capacity, size_t& outLength) {
  return nvsReadChecked("mesh", destination, capacity, outLength);
}

size_t PreferencesMeshBackend::read(uint8_t* destination, size_t capacity) {
  return nvsRead("mesh", destination, capacity);
}

bool PreferencesMeshBackend::write(const uint8_t* data, size_t length) {
  return nvsWrite("mesh", data, length);
}

}  // namespace studio
