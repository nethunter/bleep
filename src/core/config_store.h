#pragma once

#include "core/device_registry.h"

namespace studio {

enum class ConfigReadStatus : uint8_t {
  Ok,
  Missing,
  Overflow,
};

class IConfigBackend {
 public:
  using ReadStatus = ConfigReadStatus;
  static constexpr size_t kUnknownSize = static_cast<size_t>(-1);

  virtual ~IConfigBackend() = default;
  virtual size_t size() const { return kUnknownSize; }
  virtual ReadStatus readChecked(uint8_t* destination, size_t capacity,
                                 size_t& outLength) {
    const size_t stored = size();
    if (stored == 0) {
      outLength = 0;
      return ReadStatus::Missing;
    }
    if (stored != kUnknownSize && stored > capacity) {
      outLength = 0;
      return ReadStatus::Overflow;
    }
    outLength = read(destination, capacity);
    if (outLength == 0) {
      return stored != kUnknownSize ? ReadStatus::Overflow : ReadStatus::Missing;
    }
    return ReadStatus::Ok;
  }
  virtual size_t read(uint8_t* destination, size_t capacity) = 0;
  virtual bool write(const uint8_t* data, size_t length) = 0;
};

enum class ConfigLoadStatus : uint8_t {
  Loaded,
  Missing,
  Corrupt,
};

class ConfigStore {
 public:
  static constexpr uint16_t kSchemaVersion = 2;
  // Header/checksum plus 24 schema-v2 records requires 4,168 bytes.
  static constexpr size_t kMaxBlobSize = 4224;

  explicit ConfigStore(IConfigBackend& backend) : backend_(backend) {}

  ConfigLoadStatus load(DeviceRegistry& registry);
  bool save(const DeviceRegistry& registry);

 private:
  IConfigBackend& backend_;
};

}  // namespace studio
