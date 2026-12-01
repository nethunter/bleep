#pragma once

#include "core/config_store.h"

namespace studio {

class PreferencesConfigBackend : public IConfigBackend {
 public:
  size_t size() const override;
  ReadStatus readChecked(uint8_t* destination, size_t capacity,
                         size_t& outLength) override;
  size_t read(uint8_t* destination, size_t capacity) override;
  bool write(const uint8_t* data, size_t length) override;
};

class PreferencesScenesBackend : public IConfigBackend {
 public:
  size_t size() const override;
  ReadStatus readChecked(uint8_t* destination, size_t capacity,
                         size_t& outLength) override;
  size_t read(uint8_t* destination, size_t capacity) override;
  bool write(const uint8_t* data, size_t length) override;
};

class PreferencesHomeAssistantBackend : public IConfigBackend {
 public:
  size_t size() const override;
  ReadStatus readChecked(uint8_t* destination, size_t capacity,
                         size_t& outLength) override;
  size_t read(uint8_t* destination, size_t capacity) override;
  bool write(const uint8_t* data, size_t length) override;
};

class PreferencesPanelSettingsBackend : public IConfigBackend {
 public:
  size_t size() const override;
  ReadStatus readChecked(uint8_t* destination, size_t capacity,
                         size_t& outLength) override;
  size_t read(uint8_t* destination, size_t capacity) override;
  bool write(const uint8_t* data, size_t length) override;
};

class PreferencesMeshBackend : public IConfigBackend {
 public:
  size_t size() const override;
  ReadStatus readChecked(uint8_t* destination, size_t capacity,
                         size_t& outLength) override;
  size_t read(uint8_t* destination, size_t capacity) override;
  bool write(const uint8_t* data, size_t length) override;
};

}  // namespace studio
