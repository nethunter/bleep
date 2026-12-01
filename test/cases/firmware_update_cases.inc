#include "core/system_info.h"
#include "core/update_bundle.h"
#include "core/wifi_arbiter.h"

class MemoryRecoveryJournalBackend : public studio::IRecoveryJournalBackend {
 public:
  MemoryRecoveryJournalBackend() { std::memset(slots_, 0xFF, sizeof(slots_)); }

  bool readSlot(uint8_t slot, uint8_t* destination, size_t capacity) override {
    if (slot > 1 || capacity > sizeof(slots_[slot])) return false;
    std::memcpy(destination, slots_[slot], capacity);
    return true;
  }

  bool writeSlot(uint8_t slot, const uint8_t* source, size_t length) override {
    if (failWrites || slot > 1 || length > sizeof(slots_[slot])) return false;
    std::memset(slots_[slot], 0xFF, sizeof(slots_[slot]));
    std::memcpy(slots_[slot], source, length);
    lastWritten = slot;
    return true;
  }

  bool erase() override {
    if (failErase) return false;
    std::memset(slots_, 0xFF, sizeof(slots_));
    return true;
  }

  void corruptLastWrite() { slots_[lastWritten][24] ^= 0x80; }
  void corruptEmptyJournal() { slots_[0][0] = 0; }

  bool failWrites = false;
  bool failErase = false;
  uint8_t lastWritten = 0;

 private:
  uint8_t slots_[2][4096];
};

void test_firmware_update_policy_checks_five_seconds_after_idle_home() {
  studio::FirmwareUpdatePolicy policy;
  policy.begin(1000);
  TEST_ASSERT_FALSE(policy.shouldCheck(1000, true, true));
  TEST_ASSERT_FALSE(policy.shouldCheck(
      1000 + studio::FirmwareUpdatePolicy::kStartupDelayMs - 1, true, true));
  TEST_ASSERT_FALSE(policy.shouldCheck(
      1000 + studio::FirmwareUpdatePolicy::kStartupDelayMs, false, true));
  TEST_ASSERT_FALSE(policy.shouldCheck(
      1000 + studio::FirmwareUpdatePolicy::kStartupDelayMs, true, false));
  TEST_ASSERT_TRUE(policy.shouldCheck(
      1000 + studio::FirmwareUpdatePolicy::kStartupDelayMs, true, true));
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(studio::FirmwareUpdatePolicy::ScheduleState::StartupChecking),
      static_cast<int>(policy.scheduleState()));
}

void test_firmware_update_policy_defers_startup_for_foreground_then_resumes() {
  studio::FirmwareUpdatePolicy policy;
  policy.begin(0);
  policy.deferStartup();
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(studio::FirmwareUpdatePolicy::ScheduleState::DeferredByForeground),
      static_cast<int>(policy.scheduleState()));
  TEST_ASSERT_FALSE(policy.shouldCheck(
      studio::FirmwareUpdatePolicy::kStartupDelayMs, false, true));
  TEST_ASSERT_TRUE(policy.shouldCheck(
      studio::FirmwareUpdatePolicy::kStartupDelayMs, true, true));
}

void test_firmware_update_policy_immediate_daily_and_retry_scheduling() {
  studio::FirmwareUpdatePolicy policy;
  policy.begin(0);
  policy.requestImmediate();
  TEST_ASSERT_FALSE(policy.shouldCheck(1, false, true));
  TEST_ASSERT_TRUE(policy.shouldCheck(1, true, true));
  policy.checked(1, true);
  TEST_ASSERT_FALSE(policy.shouldCheck(
      1 + studio::FirmwareUpdatePolicy::kCheckIntervalMs - 1, true, true));
  TEST_ASSERT_TRUE(policy.shouldCheck(
      1 + studio::FirmwareUpdatePolicy::kCheckIntervalMs, true, true));

  const uint32_t failedAt = 1 + studio::FirmwareUpdatePolicy::kCheckIntervalMs;
  policy.checked(failedAt, false);
  TEST_ASSERT_EQUAL_UINT8(1, policy.failureCount());
  TEST_ASSERT_FALSE(policy.shouldCheck(failedAt + 60U * 60U * 1000U - 1,
                                       true, true));
  TEST_ASSERT_TRUE(policy.shouldCheck(failedAt + 60U * 60U * 1000U,
                                      true, true));
}

void test_recovery_journal_alternates_recovers_and_clears() {
  MemoryRecoveryJournalBackend backend;
  studio::RecoveryJournal journal(backend);
  studio::RecoveryRecord loaded;
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(studio::RecoveryJournalLoadStatus::Empty),
      static_cast<int>(journal.loadStatus(loaded)));
  TEST_ASSERT_FALSE(journal.load(loaded));

  studio::RecoveryRecord first;
  first.operation = studio::RecoveryOperation::InstallRequested;
  first.channel = 1;
  first.releaseSequence = 42;
  const char manifest[] = "{\"release_sequence\":42}";
  std::memcpy(first.manifest, manifest, sizeof(manifest));
  first.manifestLength = sizeof(manifest) - 1;
  first.signature[0] = 0x30;
  first.signatureLength = 1;
  TEST_ASSERT_TRUE(journal.save(first));

  studio::RecoveryRecord second = first;
  second.operation = studio::RecoveryOperation::FactoryResetRequested;
  second.releaseSequence = 43;
  TEST_ASSERT_TRUE(journal.save(second));
  TEST_ASSERT_TRUE(journal.load(loaded));
  TEST_ASSERT_EQUAL_UINT64(43, loaded.releaseSequence);

  backend.corruptLastWrite();
  TEST_ASSERT_TRUE(journal.load(loaded));
  TEST_ASSERT_EQUAL_UINT64(42, loaded.releaseSequence);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(studio::RecoveryOperation::InstallRequested),
                        static_cast<int>(loaded.operation));
  TEST_ASSERT_TRUE(journal.clear());
  TEST_ASSERT_FALSE(journal.load(loaded));

  studio::RecoveryRecord recoveryMode;
  recoveryMode.operation = studio::RecoveryOperation::RecoveryModeRequested;
  TEST_ASSERT_TRUE(journal.save(recoveryMode));
  TEST_ASSERT_TRUE(journal.load(loaded));
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(studio::RecoveryOperation::RecoveryModeRequested),
      static_cast<int>(loaded.operation));
}

void test_recovery_install_updates_recovery_before_booting_it() {
  using studio::RecoveryInstallStep;
  using studio::RecoveryOperation;

  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(RecoveryInstallStep::Reject),
      static_cast<int>(studio::recoveryInstallStep(
          RecoveryOperation::InstallRequested, 43, 42, false, false)));
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(RecoveryInstallStep::WriteRecovery),
      static_cast<int>(studio::recoveryInstallStep(
          RecoveryOperation::InstallRequested, 43, 42, true, false)));
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(RecoveryInstallStep::BootRecovery),
      static_cast<int>(studio::recoveryInstallStep(
          RecoveryOperation::InstallRequested, 43, 42, true, true)));
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(RecoveryInstallStep::Finish),
      static_cast<int>(studio::recoveryInstallStep(
          RecoveryOperation::InstallRequested, 43, 43, true, true)));
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(RecoveryInstallStep::Finish),
      static_cast<int>(studio::recoveryInstallStep(
          RecoveryOperation::ResetComplete, 43, 42, true, true)));
}

void test_early_recovery_update_preserves_new_main_health_gate() {
  TEST_ASSERT_TRUE(studio::canRunEarlyRecoveryUpdate(true, false));
  TEST_ASSERT_FALSE(studio::canRunEarlyRecoveryUpdate(true, true));
  TEST_ASSERT_FALSE(studio::canRunEarlyRecoveryUpdate(false, false));
}

void test_recovery_startup_auto_boots_only_clean_valid_main() {
  MemoryRecoveryJournalBackend backend;
  studio::RecoveryJournal journal(backend);
  studio::RecoveryRecord record;

  studio::RecoveryJournalLoadStatus status = journal.loadStatus(record);
  TEST_ASSERT_TRUE(studio::shouldAutoBootMain(status, record, true));
  TEST_ASSERT_FALSE(studio::shouldAutoBootMain(status, record, false));

  backend.corruptEmptyJournal();
  status = journal.loadStatus(record);
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(studio::RecoveryJournalLoadStatus::Corrupt),
      static_cast<int>(status));
  TEST_ASSERT_FALSE(studio::shouldAutoBootMain(status, record, true));

  MemoryRecoveryJournalBackend requestedBackend;
  studio::RecoveryJournal requestedJournal(requestedBackend);
  record.operation = studio::RecoveryOperation::RecoveryModeRequested;
  TEST_ASSERT_TRUE(requestedJournal.save(record));
  status = requestedJournal.loadStatus(record);
  TEST_ASSERT_FALSE(studio::shouldAutoBootMain(status, record, true));
}

void test_recovery_touch_requires_a_settled_release_after_reboot() {
  studio::RecoveryTouchGate gate;
  TEST_ASSERT_FALSE(gate.update(false, 0));
  TEST_ASSERT_FALSE(gate.update(false, 1499));
  TEST_ASSERT_FALSE(gate.update(true, 1500));
  TEST_ASSERT_FALSE(gate.update(true, 5000));
  TEST_ASSERT_FALSE(gate.update(false, 5010));
  TEST_ASSERT_FALSE(gate.update(false, 5309));
  TEST_ASSERT_TRUE(gate.update(false, 5310));
  TEST_ASSERT_TRUE(gate.armed());
  TEST_ASSERT_TRUE(gate.update(true, 5220));
}

void test_update_bundle_splits_manifest_and_base64_signature() {
  // Manifest bytes are exactly what the detached signature covers, including
  // the trailing newline; the second line carries the signature in base64.
  const char bundle[] =
      "{\"channel\":\"stable\",\"schema\":1}\n"
      "MEUCIQDx8vP09fb3+Pn6+/z9/v8AAQIDBAUGBwgJCgsMDQ4PEBESExQVFhcYGRobHB0eHwIgEBESExQVFhcYGRobHB0eHyA=\n";
  size_t manifestLength = 0;
  uint8_t signature[80] = {};
  size_t signatureLength = 0;
  TEST_ASSERT_TRUE(studio::splitUpdateBundle(bundle, sizeof(bundle) - 1,
                                             manifestLength, signature,
                                             sizeof(signature),
                                             signatureLength));
  TEST_ASSERT_EQUAL_UINT32(std::strlen("{\"channel\":\"stable\",\"schema\":1}\n"),
                           manifestLength);
  TEST_ASSERT_EQUAL_UINT32(71, signatureLength);
  TEST_ASSERT_EQUAL_HEX8(0x30, signature[0]);
  TEST_ASSERT_EQUAL_HEX8(0x45, signature[1]);
  TEST_ASSERT_EQUAL_HEX8(0x20, signature[70]);

  // Without the trailing newline the split still works.
  TEST_ASSERT_TRUE(studio::splitUpdateBundle(bundle, sizeof(bundle) - 2,
                                             manifestLength, signature,
                                             sizeof(signature),
                                             signatureLength));
  TEST_ASSERT_EQUAL_UINT32(71, signatureLength);

  // Malformed inputs: no signature line, a third line, bad base64, and a
  // signature larger than the buffer are all rejected.
  const char onlyManifest[] = "{\"schema\":1}\n";
  TEST_ASSERT_FALSE(studio::splitUpdateBundle(
      onlyManifest, sizeof(onlyManifest) - 1, manifestLength, signature,
      sizeof(signature), signatureLength));
  const char threeLines[] = "{\"schema\":1}\nMEUC\nextra\n";
  TEST_ASSERT_FALSE(studio::splitUpdateBundle(
      threeLines, sizeof(threeLines) - 1, manifestLength, signature,
      sizeof(signature), signatureLength));
  const char badBase64[] = "{\"schema\":1}\nME*C\n";
  TEST_ASSERT_FALSE(studio::splitUpdateBundle(
      badBase64, sizeof(badBase64) - 1, manifestLength, signature,
      sizeof(signature), signatureLength));
  uint8_t tiny[8] = {};
  TEST_ASSERT_FALSE(studio::splitUpdateBundle(bundle, sizeof(bundle) - 1,
                                              manifestLength, tiny,
                                              sizeof(tiny), signatureLength));
}

void test_wifi_arbiter_refcount_prevents_premature_off_and_cancels_settle() {
  using Action = studio::WifiArbiterState::Action;
  using Owner = studio::WifiOwner;
  using Mode = studio::WifiModeRequest;

  studio::WifiArbiterState arbiter;
  TEST_ASSERT_FALSE(arbiter.hasAnyOwner());
  TEST_ASSERT_EQUAL_UINT8(0, arbiter.ownerCount());
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Action::None),
                        static_cast<int>(arbiter.release(Owner::FirmwareUpdate, 100)));

  // Two concurrent owners: releasing one must NOT tear down Wi-Fi while the
  // second owner (Home Assistant) still holds a lease.
  arbiter.acquire(Owner::FirmwareUpdate, Mode::Station);
  arbiter.acquire(Owner::HomeAssistant, Mode::Station);
  TEST_ASSERT_EQUAL_UINT8(2, arbiter.ownerCount());
  TEST_ASSERT_TRUE(arbiter.hasOtherOwner(Owner::FirmwareUpdate));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Action::None),
                        static_cast<int>(arbiter.release(Owner::FirmwareUpdate, 500)));
  TEST_ASSERT_FALSE(arbiter.shutdownPending());
  TEST_ASSERT_TRUE(arbiter.hasOwner(Owner::HomeAssistant));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Action::None),
                        static_cast<int>(arbiter.tick(1000, false)));

  // Releasing the last owner begins two-phase teardown (250 ms settle).
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Action::BeginTeardown),
                        static_cast<int>(arbiter.release(Owner::HomeAssistant, 1000)));
  TEST_ASSERT_TRUE(arbiter.shutdownPending());
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Action::None),
                        static_cast<int>(arbiter.tick(1249, false)));

  // Re-acquiring during the 250 ms settle window must cancel the pending
  // WIFI_OFF so the new owner never loses its radio mid-association.
  arbiter.acquire(Owner::HomeAssistant, Mode::Station);
  TEST_ASSERT_FALSE(arbiter.shutdownPending());
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Action::None),
                        static_cast<int>(arbiter.tick(1500, false)));

  // Full teardown honors both settle window and connected-station grace up to
  // the 2000 ms cap.
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Action::BeginTeardown),
                        static_cast<int>(arbiter.release(Owner::HomeAssistant, 2000)));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Action::None),
                        static_cast<int>(arbiter.tick(2250, true)));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Action::None),
                        static_cast<int>(arbiter.tick(3999, true)));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Action::PowerOffRadio),
                        static_cast<int>(arbiter.tick(4000, true)));
  TEST_ASSERT_FALSE(arbiter.shutdownPending());

  // AP+STA mode tracking falls back to STA cleanly on setMode/release.
  arbiter.acquire(Owner::Portal, Mode::ApStation);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Mode::ApStation),
                        static_cast<int>(arbiter.effectiveMode()));
  TEST_ASSERT_TRUE(arbiter.setMode(Owner::Portal, Mode::Station));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Mode::Station),
                        static_cast<int>(arbiter.effectiveMode()));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Action::BeginTeardown),
                        static_cast<int>(arbiter.release(Owner::Portal, 5000)));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Action::PowerOffRadio),
                        static_cast<int>(arbiter.tick(5250, false)));
}

void test_firmware_update_policy_respects_user_activity_and_auto_check_toggle() {
  studio::FirmwareUpdatePolicy policy;
  policy.begin(1000);

  // User touch 10 s after boot must push out the startup check by 30 s.
  policy.noteUserActivity(11000);
  TEST_ASSERT_FALSE(policy.shouldCheck(
      1000 + studio::FirmwareUpdatePolicy::kStartupDelayMs, true, true, true));
  TEST_ASSERT_FALSE(policy.shouldCheck(
      11000 + studio::FirmwareUpdatePolicy::kStartupInactivityMs - 1, true,
      true, true));

  // Disabling autoUpdateCheck blocks background check even after inactivity,
  // while manual immediate check still runs.
  TEST_ASSERT_FALSE(policy.shouldCheck(
      11000 + studio::FirmwareUpdatePolicy::kStartupInactivityMs, true, true,
      false));
  policy.requestImmediate();
  TEST_ASSERT_TRUE(policy.shouldCheck(
      11000 + studio::FirmwareUpdatePolicy::kStartupInactivityMs, true, true,
      false));
  policy.checked(11000 + studio::FirmwareUpdatePolicy::kStartupInactivityMs,
                 true);

  // Periodic 24h check is also suppressed when autoUpdateCheck is disabled.
  const uint32_t nextDay =
      11000 + studio::FirmwareUpdatePolicy::kStartupInactivityMs +
      studio::FirmwareUpdatePolicy::kCheckIntervalMs;
  TEST_ASSERT_FALSE(policy.shouldCheck(nextDay, true, true, false));
  TEST_ASSERT_TRUE(policy.shouldCheck(nextDay, true, true, true));

  // DeferredByForeground also respects user activity on return to Home.
  studio::FirmwareUpdatePolicy deferred;
  deferred.begin(0);
  deferred.deferStartup();
  deferred.noteUserActivity(25000);
  TEST_ASSERT_FALSE(deferred.shouldCheck(
      studio::FirmwareUpdatePolicy::kStartupDelayMs, true, true, true));
  TEST_ASSERT_FALSE(deferred.shouldCheck(
      25000 + studio::FirmwareUpdatePolicy::kStartupInactivityMs - 1, true,
      true, true));
  TEST_ASSERT_TRUE(deferred.shouldCheck(
      25000 + studio::FirmwareUpdatePolicy::kStartupInactivityMs, true, true,
      true));
}

void test_panel_settings_v3_shoot_preferences_and_v2_compatibility() {
  // Existing v2 golden blob loads with safe shoot-preference defaults.
  const uint8_t v2Panel[] = {
      0x50, 0x53, 0x45, 0x54, 0x02, 0x00,
      0x01, 0x00, 0xbe, 0x5a, 0x62, 0x22};
  MemoryBackend v2Backend;
  v2Backend.seed(v2Panel, sizeof(v2Panel));
  studio::PanelSettingsStore v2Store(v2Backend);
  studio::PanelSettings loadedV2;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(studio::ConfigLoadStatus::Loaded),
                        static_cast<int>(v2Store.load(loadedV2)));
  TEST_ASSERT_TRUE(loadedV2.hapticEnabled);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(studio::FirmwareUpdateChannel::Stable),
                        static_cast<int>(loadedV2.firmwareUpdateChannel));
  TEST_ASSERT_TRUE(loadedV2.autoUpdateCheck);
  TEST_ASSERT_FALSE(loadedV2.cutGuard);
  TEST_ASSERT_EQUAL_UINT16(0, loadedV2.screenAutoOffSec);

  // Round-trip non-default v3 fields via PanelSettingsService + rollback.
  MemoryBackend backend;
  studio::PanelSettingsService service(backend);
  TEST_ASSERT_TRUE(service.begin());
  TEST_ASSERT_TRUE(service.get().autoUpdateCheck);
  TEST_ASSERT_FALSE(service.get().cutGuard);
  TEST_ASSERT_EQUAL_UINT16(0, service.get().screenAutoOffSec);

  TEST_ASSERT_TRUE(service.setAutoUpdateCheck(false));
  TEST_ASSERT_TRUE(service.setCutGuard(true));
  TEST_ASSERT_TRUE(service.setScreenAutoOffSec(300));
  TEST_ASSERT_FALSE(service.get().autoUpdateCheck);
  TEST_ASSERT_TRUE(service.get().cutGuard);
  TEST_ASSERT_EQUAL_UINT16(300, service.get().screenAutoOffSec);

  studio::PanelSettingsStore store(backend);
  studio::PanelSettings restored;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(studio::ConfigLoadStatus::Loaded),
                        static_cast<int>(store.load(restored)));
  TEST_ASSERT_FALSE(restored.autoUpdateCheck);
  TEST_ASSERT_TRUE(restored.cutGuard);
  TEST_ASSERT_EQUAL_UINT16(300, restored.screenAutoOffSec);

  backend.failWrites = true;
  TEST_ASSERT_FALSE(service.setCutGuard(false));
  TEST_ASSERT_TRUE(service.get().cutGuard);
  TEST_ASSERT_FALSE(service.setScreenAutoOffSec(60));
  TEST_ASSERT_EQUAL_UINT16(300, service.get().screenAutoOffSec);
  backend.failWrites = false;

  backend.corruptLastByte();
  TEST_ASSERT_EQUAL_INT(static_cast<int>(studio::ConfigLoadStatus::Corrupt),
                        static_cast<int>(store.load(restored)));
  TEST_ASSERT_TRUE(restored.autoUpdateCheck);
  TEST_ASSERT_FALSE(restored.cutGuard);
  TEST_ASSERT_EQUAL_UINT16(0, restored.screenAutoOffSec);
}

void test_bm8563_bcd_codec_round_trip_and_validation() {
  uint8_t regs[7] = {};
  int64_t decoded = 0;

  // 2025-01-01 00:00:00 UTC (Wednesday = 3)
  TEST_ASSERT_TRUE(
      studio::bm8563::encodeEpoch(studio::bm8563::kMinValidEpoch, regs));
  TEST_ASSERT_EQUAL_HEX8(0x00, regs[0]);  // VL=0, sec=00
  TEST_ASSERT_EQUAL_HEX8(0x00, regs[1]);  // min=00
  TEST_ASSERT_EQUAL_HEX8(0x00, regs[2]);  // hour=00
  TEST_ASSERT_EQUAL_HEX8(0x01, regs[3]);  // day=01
  TEST_ASSERT_EQUAL_HEX8(0x03, regs[4]);  // Wednesday
  TEST_ASSERT_EQUAL_HEX8(0x01, regs[5]);  // C=0, month=01
  TEST_ASSERT_EQUAL_HEX8(0x25, regs[6]);  // year=25 (2025)
  TEST_ASSERT_TRUE(studio::bm8563::decodeRegisters(regs, decoded));
  TEST_ASSERT_EQUAL_INT64(studio::bm8563::kMinValidEpoch, decoded);

  // Leap day: 2028-02-29 23:59:59 UTC (1835481599, Tuesday = 2)
  const int64_t leapEpoch = 1835481599LL;
  TEST_ASSERT_TRUE(studio::bm8563::encodeEpoch(leapEpoch, regs));
  TEST_ASSERT_EQUAL_HEX8(0x59, regs[0]);
  TEST_ASSERT_EQUAL_HEX8(0x59, regs[1]);
  TEST_ASSERT_EQUAL_HEX8(0x23, regs[2]);
  TEST_ASSERT_EQUAL_HEX8(0x29, regs[3]);
  TEST_ASSERT_EQUAL_HEX8(0x02, regs[4]);
  TEST_ASSERT_EQUAL_HEX8(0x02, regs[5]);
  TEST_ASSERT_EQUAL_HEX8(0x28, regs[6]);
  TEST_ASSERT_TRUE(studio::bm8563::decodeRegisters(regs, decoded));
  TEST_ASSERT_EQUAL_INT64(leapEpoch, decoded);

  // VL bit set invalidates register set.
  regs[0] |= 0x80U;
  TEST_ASSERT_FALSE(studio::bm8563::decodeRegisters(regs, decoded));
  regs[0] &= 0x7FU;
  TEST_ASSERT_TRUE(studio::bm8563::decodeRegisters(regs, decoded));

  // Non-leap Feb 29 (2025-02-29) must be rejected.
  uint8_t badLeap[7] = {0x00, 0x00, 0x12, 0x29, 0x06, 0x02, 0x25};
  TEST_ASSERT_FALSE(studio::bm8563::decodeRegisters(badLeap, decoded));

  // Year before 2025 (2024) or century=1900 must be rejected.
  uint8_t oldYear[7] = {0x00, 0x00, 0x00, 0x31, 0x02, 0x12, 0x24};
  TEST_ASSERT_FALSE(studio::bm8563::decodeRegisters(oldYear, decoded));
  uint8_t centurySet[7] = {0x00, 0x00, 0x00, 0x01, 0x03, 0x81, 0x25};
  TEST_ASSERT_FALSE(studio::bm8563::decodeRegisters(centurySet, decoded));

  // Invalid BCD nibble (0x0A) must be rejected.
  uint8_t badBcd[7] = {0x0A, 0x00, 0x00, 0x01, 0x03, 0x01, 0x25};
  TEST_ASSERT_FALSE(studio::bm8563::decodeRegisters(badBcd, decoded));

  // Encode rejects pre-2025 and post-2099 epochs.
  TEST_ASSERT_FALSE(
      studio::bm8563::encodeEpoch(studio::bm8563::kMinValidEpoch - 1, regs));
  TEST_ASSERT_FALSE(studio::bm8563::encodeEpoch(4102444800LL, regs));
}

void test_screen_auto_off_inactivity_and_wake_input_swallowing() {
  studio::ScreenAutoOff autoOff;
  autoOff.reset(1000);
  TEST_ASSERT_FALSE(autoOff.screenOff());

  // Default 0 = Always On (ADR-025).
  TEST_ASSERT_FALSE(autoOff.tick(1000 + 600000U, 0));
  TEST_ASSERT_FALSE(autoOff.screenOff());

  // Opt-in 60 s timeout turns backlight off cleanly at 60,000 ms.
  autoOff.reset(5000);
  TEST_ASSERT_FALSE(autoOff.tick(64999, 60));
  TEST_ASSERT_FALSE(autoOff.screenOff());
  TEST_ASSERT_TRUE(autoOff.tick(65000, 60));
  TEST_ASSERT_TRUE(autoOff.screenOff());
  TEST_ASSERT_FALSE(autoOff.tick(70000, 60));

  // Touch while dark wakes screen and swallows until finger lifts.
  auto touchWake = autoOff.onTouch(71000, true);
  TEST_ASSERT_TRUE(touchWake.wokeScreen);
  TEST_ASSERT_TRUE(touchWake.swallowInput);
  TEST_ASSERT_FALSE(autoOff.screenOff());

  auto touchHeld = autoOff.onTouch(71020, true);
  TEST_ASSERT_FALSE(touchHeld.wokeScreen);
  TEST_ASSERT_TRUE(touchHeld.swallowInput);

  auto touchUp = autoOff.onTouch(71040, false);
  TEST_ASSERT_FALSE(touchUp.wokeScreen);
  TEST_ASSERT_FALSE(touchUp.swallowInput);

  // Next tap after release is delivered normally and resets inactivity timer.
  auto normalTap = autoOff.onTouch(120000, true);
  TEST_ASSERT_FALSE(normalTap.wokeScreen);
  TEST_ASSERT_FALSE(normalTap.swallowInput);
  autoOff.onTouch(120050, false);
  TEST_ASSERT_FALSE(autoOff.tick(179999, 60));
  TEST_ASSERT_TRUE(autoOff.tick(180000, 60));
  TEST_ASSERT_TRUE(autoOff.screenOff());

  // Button press while dark wakes screen and swallows press/hold/release.
  auto btnWake = autoOff.onButtonPress(185000);
  TEST_ASSERT_TRUE(btnWake.wokeScreen);
  TEST_ASSERT_TRUE(btnWake.swallowInput);
  TEST_ASSERT_FALSE(autoOff.screenOff());
  TEST_ASSERT_TRUE(autoOff.swallowingButton());
  autoOff.onButtonRelease(185300);
  TEST_ASSERT_FALSE(autoOff.swallowingButton());

  auto btnNormal = autoOff.onButtonPress(186000);
  TEST_ASSERT_FALSE(btnNormal.wokeScreen);
  TEST_ASSERT_FALSE(btnNormal.swallowInput);
  autoOff.onButtonRelease(186100);

  // Disabling auto-off (timeoutSec -> 0) wakes an already-dark panel, and
  // wraparound across UINT32_MAX still fires cleanly.
  autoOff.reset(0xFFFFF000U);
  TEST_ASSERT_FALSE(autoOff.tick(0x0000D000U, 60));
  TEST_ASSERT_TRUE(autoOff.tick(0x0000DA60U, 60));
  TEST_ASSERT_TRUE(autoOff.screenOff());
  TEST_ASSERT_TRUE(autoOff.tick(0x0000DB00U, 0));
  TEST_ASSERT_FALSE(autoOff.screenOff());
}

void test_reset_reason_labels_fault_flags_and_boot_notice_formatting() {
  using studio::ResetReason;
  TEST_ASSERT_EQUAL_STRING("Power-on",
                           studio::resetReasonLabel(ResetReason::PowerOn));
  TEST_ASSERT_EQUAL_STRING("Brownout",
                           studio::resetReasonLabel(ResetReason::Brownout));
  TEST_ASSERT_EQUAL_STRING("Watchdog",
                           studio::resetReasonLabel(ResetReason::TaskWatchdog));
  TEST_ASSERT_EQUAL_STRING("Watchdog",
                           studio::resetReasonLabel(ResetReason::IntWatchdog));
  TEST_ASSERT_EQUAL_STRING("Panic",
                           studio::resetReasonLabel(ResetReason::Panic));
  TEST_ASSERT_EQUAL_STRING("Software",
                           studio::resetReasonLabel(ResetReason::Software));

  TEST_ASSERT_FALSE(studio::resetReasonIsFault(ResetReason::PowerOn));
  TEST_ASSERT_FALSE(studio::resetReasonIsFault(ResetReason::Software));
  TEST_ASSERT_TRUE(studio::resetReasonIsFault(ResetReason::Brownout));
  TEST_ASSERT_TRUE(studio::resetReasonIsFault(ResetReason::TaskWatchdog));
  TEST_ASSERT_TRUE(studio::resetReasonIsFault(ResetReason::Panic));

  char notice[96] = "";
  TEST_ASSERT_FALSE(studio::formatBootNotice(ResetReason::PowerOn, false,
                                             nullptr, notice, sizeof(notice)));
  TEST_ASSERT_EQUAL_STRING("", notice);

  TEST_ASSERT_TRUE(studio::formatBootNotice(ResetReason::Brownout, false,
                                            nullptr, notice, sizeof(notice)));
  TEST_ASSERT_EQUAL_STRING("Low power reset\nCheck battery", notice);

  TEST_ASSERT_TRUE(studio::formatBootNotice(ResetReason::TaskWatchdog, false,
                                            nullptr, notice, sizeof(notice)));
  TEST_ASSERT_EQUAL_STRING("Watchdog reset\nRecovered safely", notice);

  TEST_ASSERT_TRUE(studio::formatBootNotice(ResetReason::Brownout, true,
                                            "Press Record", notice,
                                            sizeof(notice)));
  TEST_ASSERT_EQUAL_STRING("Brownout during Press Record\nCheck cameras",
                           notice);

  TEST_ASSERT_TRUE(studio::formatBootNotice(ResetReason::TaskWatchdog, true,
                                            nullptr, notice, sizeof(notice)));
  TEST_ASSERT_EQUAL_STRING("Watchdog while armed\nCheck cameras", notice);

  studio::setBootNotice(notice);
  TEST_ASSERT_EQUAL_STRING(notice, studio::bootNotice());
  studio::setBootNotice(nullptr);
  TEST_ASSERT_EQUAL_STRING("", studio::bootNotice());
}
