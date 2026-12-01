#include "core/mesh/mesh_repository.h"

#include <Preferences.h>
#include <esp_random.h>
#include <new>

#include "core/blob_codec.h"
#include "core/mesh/mesh_initializer.h"
#include "core/preferences_store.h"

namespace studio::mesh {
namespace {

class PreferencesMeshSequenceBackend final : public ISequenceBackend {
 public:
  bool readSequence(uint32_t& highWater) override {
    Preferences preferences;
    if (!preferences.begin("studio", true)) return false;
    if (!preferences.isKey("mesh_seq")) {
      preferences.end();
      return false;
    }
    highWater = preferences.getULong("mesh_seq", 0);
    preferences.end();
    return true;
  }

  bool writeSequence(uint32_t highWater) override {
    Preferences preferences;
    if (!preferences.begin("studio", false)) return false;
    const bool ok =
        preferences.putULong("mesh_seq", highWater) == sizeof(uint32_t);
    preferences.end();
    return ok;
  }
};

struct RetainedSequenceCursor {
  uint32_t networkFingerprint = 0;
  uint32_t cursor = 0;
  uint32_t limit = 0;
  bool valid = false;
};
static_assert(sizeof(RetainedSequenceCursor) <= 16,
              "retained sequence cursor must stay compact");

uint32_t networkFingerprint(const NetworkRecord& network) {
  return studio::fnv1a(network.networkKey, sizeof(network.networkKey)) ^
         network.ivIndex;
}

Repository* instance = nullptr;
size_t users = 0;
studio::PreferencesMeshBackend backend;
PreferencesMeshSequenceBackend sequenceBackend;
Store store(backend, &sequenceBackend);
RetainedSequenceCursor retainedCursor;

bool hardwareRandom(uint8_t* output, size_t length, void*) {
  esp_fill_random(output, length);
  return true;
}

}  // namespace

Repository& repository() { return *instance; }

bool retainRepository() {
  if (instance == nullptr) {
    instance = new (std::nothrow) Repository;
    if (instance == nullptr) return false;
  }
  ++users;
  return true;
}

void releaseRepository() {
  if (users > 0) --users;
  if (users == 0) {
    if (instance != nullptr && instance->loaded()) {
      retainedCursor.networkFingerprint =
          networkFingerprint(instance->data().network);
      retainedCursor.cursor = instance->sequences().cursor();
      retainedCursor.limit = instance->sequences().limit();
      retainedCursor.valid = true;
    }
    delete instance;
    instance = nullptr;
  }
}

bool Repository::begin() {
  if (loaded_) return true;
  const studio::ConfigLoadStatus status = store.load(data_);
  if (status == studio::ConfigLoadStatus::Corrupt) return false;
  if (status == studio::ConfigLoadStatus::Missing) {
    if (!initializeNewMesh(store, data_, hardwareRandom)) return false;
    retainedCursor = {};
  }
  if (!data_.network.initialized || data_.network.nextUnicastAddress == 0 ||
      data_.network.nextUnicastAddress > 0x7fff)
    return false;
  sequences_.begin(store, data_);
  if (retainedCursor.valid &&
      retainedCursor.networkFingerprint == networkFingerprint(data_.network)) {
    sequences_.restore(retainedCursor.cursor, retainedCursor.limit);
  }
  loaded_ = true;
  return true;
}

bool Repository::save() { return loaded_ && store.save(data_); }

bool Repository::replace(const StoreData& replacement) {
  if (!loaded_ || !persistReplacement(store, data_, replacement)) return false;
  if (retainedCursor.valid &&
      retainedCursor.networkFingerprint != networkFingerprint(data_.network)) {
    retainedCursor = {};
    sequences_.begin(store, data_);
  }
  return true;
}

}  // namespace studio::mesh
