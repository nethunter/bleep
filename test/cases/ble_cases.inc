void test_ble_central_lazy_lifetime_and_slot_exhaustion() {
  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  BleTestDelegate delegates[CONFIG_MAX_ACTIVE_LINKS + 1];
  studio::ble::LinkHandle handles[CONFIG_MAX_ACTIVE_LINKS] = {};

  TEST_ASSERT_FALSE(backend.initialized());
  for (size_t i = 0; i < CONFIG_MAX_ACTIVE_LINKS; ++i) {
    handles[i] = central.acquire(delegates[i], {});
    TEST_ASSERT_NOT_EQUAL(studio::ble::kInvalidLinkHandle, handles[i]);
  }
  TEST_ASSERT_TRUE(backend.initialized());
  TEST_ASSERT_EQUAL_UINT32(1, backend.beginCalls());
  TEST_ASSERT_EQUAL_UINT32(
      studio::ble::kInvalidLinkHandle,
      central.acquire(delegates[CONFIG_MAX_ACTIVE_LINKS], {}));

  for (studio::ble::LinkHandle handle : handles) {
    central.release(handle);
  }
  TEST_ASSERT_FALSE(backend.initialized());
  TEST_ASSERT_EQUAL_UINT32(1, backend.shutdownCalls());
}

void test_ble_central_timing_and_readiness_reset_on_release() {
  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  BleTestDelegate delegate;
  studio::ble::LinkHandle link = central.acquire(delegate, {});
  central.loop(25);
  TEST_ASSERT_TRUE(central.requestScan(link));
  TEST_ASSERT_EQUAL_UINT32(25, central.timingStartedAt(link));
  central.markProtocolReady(link);
  TEST_ASSERT_TRUE(central.protocolReady(link));

  central.release(link);
  TEST_ASSERT_FALSE(central.protocolReady(link));
  TEST_ASSERT_EQUAL_UINT32(0, central.timingStartedAt(link));

  link = central.acquire(delegate, {});
  central.loop(100);
  TEST_ASSERT_TRUE(central.requestScan(link));
  TEST_ASSERT_EQUAL_UINT32(100, central.timingStartedAt(link));
  TEST_ASSERT_FALSE(central.protocolReady(link));
  central.release(link);
}

void test_ble_central_pauses_scan_for_peripheral_gatt_mutation() {
  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  BleTestDelegate delegate;
  const studio::ble::LinkHandle link = central.acquire(delegate, {});

  TEST_ASSERT_TRUE(central.requestScan(link));
  TEST_ASSERT_TRUE(backend.scanRunning());
  const uint32_t startsBeforePause = backend.scanStarts();
  central.pauseScanForGattMutation();
  TEST_ASSERT_FALSE(backend.scanRunning());
  TEST_ASSERT_EQUAL_UINT32(1, backend.scanStops());
  TEST_ASSERT_TRUE(central.scanning(link));

  central.loop(1);
  TEST_ASSERT_TRUE(backend.scanRunning());
  TEST_ASSERT_EQUAL_UINT32(startsBeforePause + 1, backend.scanStarts());
  central.release(link);
}

void test_ble_central_suspends_shared_scan_during_connect_and_security() {
  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  BleTestDelegate connecting;
  BleTestDelegate scanning;
  studio::ble::ConnectPolicy policy;
  policy.security = studio::ble::SecurityPolicy::BondSecure;
  const studio::ble::LinkHandle connectingLink =
      central.acquire(connecting, policy);
  const studio::ble::LinkHandle scanningLink = central.acquire(scanning, {});
  connecting.central = &central;
  connecting.requestSecurityOnConnect = true;

  TEST_ASSERT_TRUE(central.requestScan(scanningLink));
  TEST_ASSERT_TRUE(backend.scanRunning());
  TEST_ASSERT_TRUE(central.requestConnect(
      connectingLink, bleAddress("11:22:33:44:55:66")));
  TEST_ASSERT_FALSE(backend.scanRunning());
  TEST_ASSERT_TRUE(central.scanning(scanningLink));

  studio::ble::Event connected;
  connected.type = studio::ble::EventType::Connected;
  connected.link = connectingLink;
  TEST_ASSERT_TRUE(backend.emit(connected));
  central.loop(100);
  TEST_ASSERT_TRUE(connecting.securityRequested);
  TEST_ASSERT_FALSE(backend.scanRunning());

  studio::ble::Event secured;
  secured.type = studio::ble::EventType::SecurityComplete;
  secured.link = connectingLink;
  secured.succeeded = true;
  TEST_ASSERT_TRUE(backend.emit(secured));
  central.loop(101);
  TEST_ASSERT_TRUE(backend.scanRunning());
  TEST_ASSERT_TRUE(central.scanning(scanningLink));

  central.release(connectingLink);
  central.release(scanningLink);
}

void test_ble_central_ignores_queued_event_from_evicted_link_generation() {
  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  BleTestDelegate first;
  BleTestDelegate replacement;

  const studio::ble::LinkHandle oldLink = central.acquire(first, {});
  studio::ble::Event staleConnected;
  staleConnected.type = studio::ble::EventType::Connected;
  staleConnected.link = oldLink;
  TEST_ASSERT_TRUE(backend.emit(staleConnected));

  central.release(oldLink);
  const studio::ble::LinkHandle newLink = central.acquire(replacement, {});
  TEST_ASSERT_EQUAL_UINT32(oldLink, newLink);
  central.loop(10);
  TEST_ASSERT_EQUAL_UINT32(0, replacement.events);

  studio::ble::Event currentConnected;
  currentConnected.type = studio::ble::EventType::Connected;
  currentConnected.link = newLink;
  TEST_ASSERT_TRUE(backend.emit(currentConnected));
  central.loop(20);
  TEST_ASSERT_EQUAL_UINT32(1, replacement.events);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(studio::ble::EventType::Connected),
                        static_cast<int>(replacement.lastEvent));
  central.release(newLink);
}

void test_ble_central_shared_scan_claims_and_independent_release() {
  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  BleTestDelegate first;
  BleTestDelegate second;
  first.central = &central;
  first.selectAdvertisements = true;
  const studio::ble::LinkHandle firstLink = central.acquire(first, {});
  const studio::ble::LinkHandle secondLink = central.acquire(second, {});
  TEST_ASSERT_TRUE(central.requestScan(firstLink));
  TEST_ASSERT_TRUE(central.requestScan(secondLink));
  TEST_ASSERT_EQUAL_UINT32(1, backend.scanStarts());

  const studio::ble::Advertisement advertisement =
      bleAdvertisement("11:22:33:44:55:66", "Portacapture X8", 0xfff0);
  backend.emitAdvertisement(advertisement);
  central.loop(10);
  TEST_ASSERT_EQUAL_UINT32(1, first.advertisements);
  TEST_ASSERT_EQUAL_UINT32(1, second.advertisements);
  TEST_ASSERT_TRUE(first.selected);
  TEST_ASSERT_FALSE(backend.scanRunning());
  TEST_ASSERT_TRUE(central.scanning(secondLink));
  TEST_ASSERT_FALSE(
      central.selectAdvertisement(secondLink, advertisement));

  studio::ble::Event connected;
  connected.type = studio::ble::EventType::Connected;
  connected.link = firstLink;
  TEST_ASSERT_TRUE(backend.emit(connected));
  central.loop(11);
  TEST_ASSERT_TRUE(backend.scanRunning());

  central.release(secondLink);
  TEST_ASSERT_FALSE(backend.scanRunning());
  TEST_ASSERT_EQUAL_UINT32(1, central.activeCount());
  central.release(firstLink);
}

void test_ble_central_concurrent_links_retry_watchdog_and_security() {
  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  BleTestDelegate first;
  BleTestDelegate second;
  studio::ble::ConnectPolicy policy;
  policy.security = studio::ble::SecurityPolicy::BondSecure;
  policy.connectWatchdogMs = 6000;
  const studio::ble::LinkHandle firstLink = central.acquire(first, policy);
  const studio::ble::LinkHandle secondLink = central.acquire(second, {});
  first.central = &central;
  first.requestSecurityOnConnect = true;
  TEST_ASSERT_TRUE(
      central.requestConnect(firstLink, bleAddress("11:22:33:44:55:66")));
  TEST_ASSERT_TRUE(
      central.requestConnect(secondLink, bleAddress("22:33:44:55:66:77")));
  TEST_ASSERT_EQUAL_UINT32(1, backend.connectCalls(firstLink));
  TEST_ASSERT_EQUAL_UINT32(0, backend.connectCalls(secondLink));

  studio::ble::Event connected;
  connected.type = studio::ble::EventType::Connected;
  connected.link = firstLink;
  backend.emit(connected);
  central.loop(100);
  TEST_ASSERT_FALSE(central.protocolReady(firstLink));
  TEST_ASSERT_EQUAL_UINT32(1, backend.parameterUpdateCalls(firstLink));
  TEST_ASSERT_EQUAL_UINT16(6, backend.lastParameters(firstLink).minInterval);
  TEST_ASSERT_TRUE(first.securityRequested);
  TEST_ASSERT_EQUAL_UINT32(1, backend.secureCalls(firstLink));
  TEST_ASSERT_EQUAL_UINT32(0, backend.connectCalls(secondLink));
  studio::ble::Event secured;
  secured.type = studio::ble::EventType::SecurityComplete;
  secured.link = firstLink;
  secured.succeeded = true;
  backend.emit(secured);
  central.loop(200);
  TEST_ASSERT_EQUAL_UINT32(1, backend.connectCalls(secondLink));
  backend.setParameterUpdateResult(false);
  central.markProtocolReady(firstLink);
  TEST_ASSERT_TRUE(central.protocolReady(firstLink));
  TEST_ASSERT_EQUAL_UINT32(2, backend.parameterUpdateCalls(firstLink));
  TEST_ASSERT_EQUAL_UINT16(24, backend.lastParameters(firstLink).minInterval);

  studio::ble::Event failed;
  failed.type = studio::ble::EventType::ConnectFailed;
  failed.link = secondLink;
  backend.emit(failed);
  central.loop(200);
  central.loop(1699);
  TEST_ASSERT_EQUAL_UINT32(1, backend.connectCalls(secondLink));
  central.loop(1700);
  TEST_ASSERT_EQUAL_UINT32(2, backend.connectCalls(secondLink));

  backend.emit(failed);
  central.loop(1701);
  central.loop(4700);
  TEST_ASSERT_EQUAL_UINT32(2, backend.connectCalls(secondLink));
  central.loop(4701);
  TEST_ASSERT_EQUAL_UINT32(3, backend.connectCalls(secondLink));

  // After three failed direct attempts, rediscover the peer rather than
  // retrying a potentially stale saved address forever. Passive scanning
  // resumes immediately; the backoff only settles direct re-attempts.
  backend.emit(failed);
  central.loop(4702);
  TEST_ASSERT_TRUE(backend.scanRunning());
  // A known peer that just failed to establish re-advertises once after a
  // long silence, so the scan stays continuous for 15 s instead of pausing
  // between 4 s bursts; the usual duty cycle resumes afterwards.
  central.loop(8702);
  TEST_ASSERT_TRUE(backend.scanRunning());
  central.loop(12702);
  TEST_ASSERT_TRUE(backend.scanRunning());
  central.loop(16702);
  TEST_ASSERT_TRUE(backend.scanRunning());
  central.loop(20701);
  TEST_ASSERT_TRUE(backend.scanRunning());
  central.loop(20702);
  TEST_ASSERT_FALSE(backend.scanRunning());
  central.loop(22201);
  TEST_ASSERT_FALSE(backend.scanRunning());
  central.loop(22202);
  TEST_ASSERT_TRUE(backend.scanRunning());

  TEST_ASSERT_TRUE(central.requestConnect(
      secondLink, bleAddress("22:33:44:55:66:77")));
  central.loop(28202);
  TEST_ASSERT_TRUE(backend.disconnectCalls(secondLink) > 0);
  central.release(firstLink);
  TEST_ASSERT_FALSE(central.protocolReady(firstLink));
  central.release(secondLink);
}

void test_ble_central_scan_first_policy_connects_on_advertisement() {
  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  BleTestDelegate delegate;
  studio::ble::ConnectPolicy policy;
  policy.directAttemptsBeforeScan = 0;
  const studio::ble::LinkHandle link = central.acquire(delegate, policy);

  // With no direct attempts the central listens and connects on the next
  // advertisement from the saved address, scanning continuously meanwhile.
  TEST_ASSERT_TRUE(
      central.requestConnect(link, bleAddress("11:22:33:44:55:66")));
  central.loop(1);
  TEST_ASSERT_EQUAL_UINT32(0, backend.connectCalls(link));
  TEST_ASSERT_TRUE(backend.scanRunning());
  central.loop(4001);
  TEST_ASSERT_TRUE(backend.scanRunning());
  central.loop(5000);
  TEST_ASSERT_TRUE(backend.scanRunning());

  studio::ble::Advertisement advertisement;
  advertisement.address = bleAddress("11:22:33:44:55:66");
  TEST_ASSERT_TRUE(central.selectAdvertisement(link, advertisement));
  TEST_ASSERT_EQUAL_UINT32(1, backend.connectCalls(link));

  // A failed establishment goes straight back to listening, no backoff.
  studio::ble::Event failed;
  failed.type = studio::ble::EventType::ConnectFailed;
  failed.link = link;
  backend.emit(failed);
  central.loop(5001);
  TEST_ASSERT_TRUE(backend.scanRunning());
  TEST_ASSERT_EQUAL_UINT32(1, backend.connectCalls(link));
  central.release(link);
}

void test_tascam_reconnect_scans_after_one_direct_failure() {
  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  BleTestDelegate delegate;
  studio::ble::ConnectPolicy policy;
  policy.directAttemptsBeforeScan = tascam_x8::kDirectAttemptsBeforeScan;
  const studio::ble::LinkHandle link = central.acquire(delegate, policy);

  TEST_ASSERT_TRUE(
      central.requestConnect(link, bleAddress("11:22:33:44:55:66")));
  TEST_ASSERT_EQUAL_UINT32(1, backend.connectCalls(link));

  studio::ble::Event failed;
  failed.type = studio::ble::EventType::ConnectFailed;
  failed.link = link;
  backend.emit(failed);
  // The single direct attempt is followed by passive scanning immediately:
  // listening does not disturb the peripheral, so no backoff applies, and
  // the scan stays continuous while the wake is pending.
  central.loop(1);
  TEST_ASSERT_TRUE(backend.scanRunning());
  TEST_ASSERT_EQUAL_UINT32(1, backend.connectCalls(link));
  central.loop(1501);
  TEST_ASSERT_EQUAL_UINT32(1, backend.connectCalls(link));
  central.loop(4001);
  TEST_ASSERT_TRUE(backend.scanRunning());
  central.release(link);
}

void test_zhiyun_reconnect_scans_after_one_direct_failure() {
  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  BleTestDelegate delegate;
  studio::ble::ConnectPolicy policy;
  policy.directAttemptsBeforeScan = zhiyun_light::kDirectAttemptsBeforeScan;
  const studio::ble::LinkHandle link = central.acquire(delegate, policy);

  TEST_ASSERT_TRUE(
      central.requestConnect(link, bleAddress("11:22:33:44:55:66")));
  TEST_ASSERT_EQUAL_UINT32(1, backend.connectCalls(link));

  studio::ble::Event failed;
  failed.type = studio::ble::EventType::ConnectFailed;
  failed.link = link;
  backend.emit(failed);
  // The single direct attempt is followed by passive scanning immediately:
  // listening does not disturb the peripheral, so no backoff applies.
  central.loop(1);
  TEST_ASSERT_TRUE(backend.scanRunning());
  TEST_ASSERT_EQUAL_UINT32(1, backend.connectCalls(link));
  central.loop(1501);
  TEST_ASSERT_EQUAL_UINT32(1, backend.connectCalls(link));
  central.release(link);
}

void test_ble_central_protocol_failure_can_stop_retry() {
  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  BleTestDelegate delegate;
  const studio::ble::LinkHandle link = central.acquire(delegate, {});
  TEST_ASSERT_TRUE(
      central.requestConnect(link, bleAddress("11:22:33:44:55:66")));
  TEST_ASSERT_EQUAL_UINT32(1, backend.connectCalls(link));

  studio::ble::Event connected;
  connected.type = studio::ble::EventType::Connected;
  connected.link = link;
  backend.emit(connected);
  central.loop(100);
  central.markProtocolFailed(link, false);
  TEST_ASSERT_EQUAL_UINT32(1, backend.disconnectCalls(link));

  studio::ble::Event disconnected;
  disconnected.type = studio::ble::EventType::Disconnected;
  disconnected.link = link;
  backend.emit(disconnected);
  central.loop(101);
  central.loop(10000);
  TEST_ASSERT_EQUAL_UINT32(1, backend.connectCalls(link));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(studio::ble::LinkPhase::Idle),
                        static_cast<int>(central.phase(link)));
  central.release(link);
}

void test_ble_central_cancelled_connect_failure_does_not_retry() {
  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  BleTestDelegate delegate;
  const studio::ble::LinkHandle link = central.acquire(delegate, {});
  TEST_ASSERT_TRUE(
      central.requestConnect(link, bleAddress("11:22:33:44:55:66")));
  TEST_ASSERT_EQUAL_UINT32(1, backend.connectCalls(link));

  central.disconnect(link);
  studio::ble::Event failed;
  failed.type = studio::ble::EventType::ConnectFailed;
  failed.link = link;
  TEST_ASSERT_TRUE(backend.emit(failed));
  central.loop(1);
  central.loop(10000);

  TEST_ASSERT_EQUAL_UINT32(1, backend.connectCalls(link));
  TEST_ASSERT_FALSE(backend.scanRunning());
  TEST_ASSERT_EQUAL_INT(static_cast<int>(studio::ble::LinkPhase::Idle),
                        static_cast<int>(central.phase(link)));
  central.release(link);
}

void test_ble_central_uses_bounded_scan_bursts() {
  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  BleTestDelegate delegate;
  const studio::ble::LinkHandle link = central.acquire(delegate, {});
  central.loop(100);
  TEST_ASSERT_TRUE(central.requestScan(link));
  TEST_ASSERT_TRUE(backend.scanRunning());
  TEST_ASSERT_EQUAL_UINT32(1, backend.scanStarts());

  central.loop(4099);
  TEST_ASSERT_TRUE(backend.scanRunning());
  central.loop(4100);
  TEST_ASSERT_FALSE(backend.scanRunning());
  central.loop(5599);
  TEST_ASSERT_FALSE(backend.scanRunning());
  central.loop(5600);
  TEST_ASSERT_TRUE(backend.scanRunning());
  TEST_ASSERT_EQUAL_UINT32(2, backend.scanStarts());
  central.release(link);
}

void test_ble_central_parser_bonds_and_queue_overflow() {
  const studio::ble::Advertisement advertisement =
      bleAdvertisement("11:22:33:44:55:66", "Shark Nano II", 0xfff0);
  TEST_ASSERT_TRUE(
      studio::ble::advertisementNameEquals(advertisement, "Shark Nano II"));
  TEST_ASSERT_TRUE(
      studio::ble::advertisementNameContains(advertisement, "Nano"));
  TEST_ASSERT_TRUE(studio::ble::advertisesService(advertisement, "fff0"));

  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  TEST_ASSERT_TRUE(
      central.deleteBond(bleAddress("11:22:33:44:55:66")));
  TEST_ASSERT_EQUAL_UINT32(1, backend.bondDeleteCalls());
  TEST_ASSERT_FALSE(backend.initialized());

  for (size_t i = 0; i < CONFIG_BLE_EVENT_QUEUE_SIZE + 2; ++i) {
    backend.emitAdvertisement(advertisement);
  }
  TEST_ASSERT_EQUAL_UINT32(2, backend.droppedEvents());
}

void test_ble_device_advertisement_matchers() {
  const studio::ble::Advertisement sharkAdvertisement =
      bleAdvertisement("11:22:33:44:55:66", "Shark Nano II", 0xfff0);
  TEST_ASSERT_TRUE(shark::matchesAdvertisement(sharkAdvertisement));
  const studio::ble::Advertisement tascamAdvertisement =
      bleAdvertisement("22:33:44:55:66:77", tascam_x8::kDeviceName, 0x1800);
  TEST_ASSERT_TRUE(tascam_x8::matchesAdvertisement(tascamAdvertisement));
  TEST_ASSERT_TRUE(tascam_x8::matchesSavedAdvertisement(
      tascamAdvertisement, "22:33:44:55:66:77", 0));
  TEST_ASSERT_FALSE(tascam_x8::matchesSavedAdvertisement(
      tascamAdvertisement, "33:44:55:66:77:88", 0));
  TEST_ASSERT_FALSE(tascam_x8::matchesSavedAdvertisement(
      tascamAdvertisement, "22:33:44:55:66:77", 1));
  const uint8_t tascamUuid[16] = {
      0x24, 0x56, 0xe1, 0xb9, 0x26, 0xe2, 0x8f, 0x83,
      0xe7, 0x44, 0xf3, 0x4f, 0x01, 0xe9, 0xd7, 0x01};
  TEST_ASSERT_TRUE(
      tascam_x8::matchesAdvertisement(bleAdvertisement128(tascamUuid)));
  TEST_ASSERT_FALSE(tascam_x8::matchesAdvertisement(
      bleAdvertisement("22:33:44:55:66:77", "ANNA-B1-BC5A07", 0x1800)));
  const studio::ble::Advertisement unprovisionedAmaran =
      bleAdvertisement("44:55:66:77:88:99", "Amaran", 0x1827);
  TEST_ASSERT_TRUE(studio::ble::advertisesService(unprovisionedAmaran, "1827"));

  studio::ble::Advertisement provisioningIdentity = unprovisionedAmaran;
  const uint8_t provisioningData[] = {
      21, 0x16, 0x27, 0x18,
      0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
      0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x40, 0x00};
  std::memcpy(provisioningIdentity.payload + provisioningIdentity.payloadLength,
              provisioningData, sizeof(provisioningData));
  provisioningIdentity.payloadLength += sizeof(provisioningData);
  uint8_t deviceUuid[16] = {};
  uint8_t oobInformation[2] = {};
  TEST_ASSERT_TRUE(studio::ble::meshProvisioningIdentity(
      provisioningIdentity, deviceUuid, oobInformation));
  const uint8_t expectedUuid[] = {
      0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
      0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};
  TEST_ASSERT_EQUAL_UINT8_ARRAY(expectedUuid, deviceUuid,
                                sizeof(expectedUuid));
  TEST_ASSERT_EQUAL_HEX8(0x40, oobInformation[0]);
  TEST_ASSERT_EQUAL_HEX8(0x00, oobInformation[1]);
  provisioningIdentity.payload[provisioningIdentity.payloadLength - 20] = 0x28;
  TEST_ASSERT_FALSE(studio::ble::meshProvisioningIdentity(
      provisioningIdentity, deviceUuid, oobInformation));

  const uint8_t triggerUuid[16] = {
      0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00,
      0x00, 0x00, 0xd8, 0x49, 0x2f, 0xff, 0xa8, 0x21};
  TEST_ASSERT_TRUE(canon_trigger::matchesAdvertisement(
      bleAdvertisement128(triggerUuid)));

  studio::ble::Advertisement canonAdvertisement;
  canonAdvertisement.address = bleAddress("33:44:55:66:77:88");
  canonAdvertisement.payload[0] = 3;
  canonAdvertisement.payload[1] = 0xff;
  canonAdvertisement.payload[2] = 0xa9;
  canonAdvertisement.payload[3] = 0x01;
  canonAdvertisement.payloadLength = 4;
  TEST_ASSERT_TRUE(
      canon_ble::matchesAdvertisement(canonAdvertisement));
}

void test_ble_central_disconnect_non_connected_transitions_immediately() {
  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  BleTestDelegate first;
  BleTestDelegate second;
  const studio::ble::LinkHandle firstLink = central.acquire(first, {});
  const studio::ble::LinkHandle secondLink = central.acquire(second, {});

  TEST_ASSERT_TRUE(
      central.requestConnect(firstLink, bleAddress("11:22:33:44:55:66")));
  TEST_ASSERT_TRUE(
      central.requestConnect(secondLink, bleAddress("22:33:44:55:66:77")));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(studio::ble::LinkPhase::Connecting),
                        static_cast<int>(central.phase(firstLink)));
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(studio::ble::LinkPhase::WaitingConnect),
      static_cast<int>(central.phase(secondLink)));

  // Disconnecting a WaitingConnect link must NOT strand it in Disconnecting.
  central.disconnect(secondLink, false);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(studio::ble::LinkPhase::Idle),
                        static_cast<int>(central.phase(secondLink)));

  // Disconnecting a Scanning link with reconnect transitions to WaitingRetry.
  TEST_ASSERT_TRUE(central.requestScan(secondLink));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(studio::ble::LinkPhase::Scanning),
                        static_cast<int>(central.phase(secondLink)));
  central.disconnect(secondLink, true, 500);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(studio::ble::LinkPhase::WaitingRetry),
                        static_cast<int>(central.phase(secondLink)));

  central.release(firstLink);
  central.release(secondLink);
}

void test_ble_central_radio_lease_decoupled_from_link_slots() {
  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  BleTestDelegate observer;
  BleTestDelegate delegates[CONFIG_MAX_ACTIVE_LINKS];
  studio::ble::LinkHandle handles[CONFIG_MAX_ACTIVE_LINKS] = {};

  TEST_ASSERT_FALSE(central.begun());
  TEST_ASSERT_FALSE(central.radioActive());
  TEST_ASSERT_TRUE(central.retainRadio());
  TEST_ASSERT_TRUE(central.begun());
  TEST_ASSERT_TRUE(central.radioActive());
  TEST_ASSERT_EQUAL_UINT32(0, central.activeCount());
  TEST_ASSERT_EQUAL_UINT32(1, central.radioLeaseCount());
  TEST_ASSERT_EQUAL_UINT32(1, backend.beginCalls());

  // All central link slots remain available while peripheral radio lease is held.
  for (size_t i = 0; i < CONFIG_MAX_ACTIVE_LINKS; ++i) {
    handles[i] = central.acquire(delegates[i], {});
    TEST_ASSERT_NOT_EQUAL(studio::ble::kInvalidLinkHandle, handles[i]);
  }
  TEST_ASSERT_EQUAL_UINT32(CONFIG_MAX_ACTIVE_LINKS, central.activeCount());

  // Passive scan observer receives advertisements without holding a link slot.
  TEST_ASSERT_TRUE(central.setRadioScanObserver(&observer, true));
  TEST_ASSERT_TRUE(backend.scanRunning());
  const studio::ble::Advertisement adv =
      bleAdvertisement("aa:bb:cc:dd:ee:01", "Insta360 X5", 0xce80);
  TEST_ASSERT_TRUE(backend.emitAdvertisement(adv));
  central.loop(10);
  TEST_ASSERT_EQUAL_UINT32(1, observer.advertisements);
  TEST_ASSERT_TRUE(central.setRadioScanObserver(&observer, false));
  TEST_ASSERT_FALSE(backend.scanRunning());

  // Releasing all central links keeps NimBLE alive while radioLeaseCount > 0.
  for (studio::ble::LinkHandle handle : handles) {
    central.release(handle);
  }
  TEST_ASSERT_EQUAL_UINT32(0, central.activeCount());
  TEST_ASSERT_TRUE(central.begun());
  TEST_ASSERT_TRUE(central.radioActive());
  TEST_ASSERT_EQUAL_UINT32(0, backend.shutdownCalls());

  // Releasing the final radio lease tears down the backend cleanly.
  central.releaseRadio();
  TEST_ASSERT_FALSE(central.begun());
  TEST_ASSERT_FALSE(central.radioActive());
  TEST_ASSERT_EQUAL_UINT32(0, central.radioLeaseCount());
  TEST_ASSERT_EQUAL_UINT32(1, backend.shutdownCalls());
}

void test_ble_central_pre_connect_params_cache_and_interactive_scan() {
  studio::ble::FakeBleBackend backend;
  studio::ble::BleCentral central(backend);
  BleTestDelegate delegate;
  studio::ble::ConnectPolicy policy;
  policy.directAttemptsBeforeScan = 1;
  const studio::ble::LinkHandle link = central.acquire(delegate, policy);

  central.loop(1000);
  TEST_ASSERT_TRUE(
      central.requestConnect(link, bleAddress("11:22:33:44:55:66")));
  TEST_ASSERT_EQUAL_UINT32(1, backend.preferredParameterCalls(link));
  TEST_ASSERT_EQUAL_UINT16(6, backend.lastPreferredParameters(link).minInterval);
  TEST_ASSERT_EQUAL_UINT16(12, backend.lastPreferredParameters(link).maxInterval);

  // Slow connect failure after 5 s must reset stageStartedMs on scan fallback
  // so the full 15 s continuous wake scan runs from t=6000..21000.
  studio::ble::Event failed;
  failed.type = studio::ble::EventType::ConnectFailed;
  failed.link = link;
  TEST_ASSERT_TRUE(backend.emit(failed));
  central.loop(6000);
  TEST_ASSERT_TRUE(backend.scanRunning());
  TEST_ASSERT_EQUAL_UINT16(60, backend.lastScanWindow());
  central.loop(10000);
  TEST_ASSERT_TRUE(backend.scanRunning());
  central.loop(14000);
  TEST_ASSERT_TRUE(backend.scanRunning());
  central.loop(18000);
  TEST_ASSERT_TRUE(backend.scanRunning());
  central.loop(21999);
  TEST_ASSERT_TRUE(backend.scanRunning());
  central.loop(22000);
  TEST_ASSERT_FALSE(backend.scanRunning());

  // Interactive scan boosts window to 60/100 and restores 40/100 when cleared.
  central.setInteractiveScan(true);
  central.loop(23500);
  TEST_ASSERT_TRUE(backend.scanRunning());
  TEST_ASSERT_EQUAL_UINT16(60, backend.lastScanWindow());
  central.setInteractiveScan(false);
  central.loop(27500);
  TEST_ASSERT_FALSE(backend.scanRunning());
  central.loop(29000);
  TEST_ASSERT_TRUE(backend.scanRunning());
  TEST_ASSERT_EQUAL_UINT16(CONFIG_BLE_SCAN_WINDOW_UNITS,
                           backend.lastScanWindow());

  // Ready supervisionTimeout is raised to at least 500 (5 s), and
  // markProtocolFailed invalidates cached attributes.
  TEST_ASSERT_TRUE(
      central.requestConnect(link, bleAddress("11:22:33:44:55:66")));
  studio::ble::Event connected;
  connected.type = studio::ble::EventType::Connected;
  connected.link = link;
  TEST_ASSERT_TRUE(backend.emit(connected));
  central.loop(29100);
  central.markProtocolReady(link);
  TEST_ASSERT_GREATER_OR_EQUAL_UINT16(
      500, backend.lastParameters(link).supervisionTimeout);

  central.markProtocolFailed(link, false);
  TEST_ASSERT_EQUAL_UINT32(1, backend.cacheInvalidateCalls(link));
  central.release(link);
}

void test_mesh_store_separate_sequence_backend_and_cursor_restore() {
  struct CountingMemoryBackend final : public MemoryBackend {
    uint32_t writeCount = 0;
    bool write(const uint8_t* data, size_t length) override {
      ++writeCount;
      return MemoryBackend::write(data, length);
    }
  };
  struct MemorySequenceBackend final : public studio::mesh::ISequenceBackend {
    bool present = false;
    uint32_t value = 0;
    uint32_t writeCount = 0;
    bool readSequence(uint32_t& highWater) override {
      if (!present) return false;
      highWater = value;
      return true;
    }
    bool writeSequence(uint32_t highWater) override {
      present = true;
      value = highWater;
      ++writeCount;
      return true;
    }
  };

  CountingMemoryBackend blobBackend;
  MemorySequenceBackend seqBackend;
  studio::mesh::Store store(blobBackend, &seqBackend);

  studio::mesh::StoreData data;
  data.network.initialized = true;
  data.network.sequenceHighWater = 512;
  TEST_ASSERT_TRUE(store.save(data));
  const uint32_t blobWritesAfterSave = blobBackend.writeCount;
  TEST_ASSERT_EQUAL_UINT32(1, blobWritesAfterSave);

  // Reserving a sequence block writes ONLY the 4 B sequence key, not the blob.
  studio::mesh::SequenceAllocator allocator;
  TEST_ASSERT_TRUE(allocator.begin(store, data));
  uint32_t seq = 0;
  TEST_ASSERT_TRUE(allocator.next(seq));
  TEST_ASSERT_EQUAL_UINT32(512, seq);
  TEST_ASSERT_EQUAL_UINT32(blobWritesAfterSave, blobBackend.writeCount);
  TEST_ASSERT_EQUAL_UINT32(512 + studio::mesh::kSequenceBlockSize,
                           seqBackend.value);

  // Restoring the retained cursor across an idle reload avoids burning a block.
  const uint32_t savedCursor = allocator.cursor();
  const uint32_t savedLimit = allocator.limit();
  const uint32_t seqWritesBeforeReload = seqBackend.writeCount;
  studio::mesh::StoreData reloaded;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(studio::ConfigLoadStatus::Loaded),
                        static_cast<int>(store.load(reloaded)));
  TEST_ASSERT_EQUAL_UINT32(512 + studio::mesh::kSequenceBlockSize,
                           reloaded.network.sequenceHighWater);

  studio::mesh::SequenceAllocator resumed;
  TEST_ASSERT_TRUE(resumed.begin(store, reloaded));
  resumed.restore(savedCursor, savedLimit);
  TEST_ASSERT_TRUE(resumed.next(seq));
  TEST_ASSERT_EQUAL_UINT32(513, seq);
  TEST_ASSERT_EQUAL_UINT32(seqWritesBeforeReload, seqBackend.writeCount);
}

void test_proxy_transport_cooldown_and_zhiyun_to_aputure_failover() {
  studio::mesh::StoreData store;
  store.nodeCount = 3;
  store.nodes[0].instanceId = 41;
  store.nodes[0].model = studio::DriverId::AputureLight;
  store.nodes[1].instanceId = 42;
  store.nodes[1].model = studio::DriverId::ZhiyunLight;
  store.nodes[2].instanceId = 43;
  store.nodes[2].model = studio::DriverId::ZhiyunLight;

  studio::mesh::ProxyTransport transport;
  TEST_ASSERT_TRUE(transport.acquire(41));
  TEST_ASSERT_TRUE(transport.acquire(42));
  TEST_ASSERT_TRUE(transport.acquire(43));

  transport.noteConnectAttemptStarted(1000);
  TEST_ASSERT_EQUAL_UINT32(42, transport.preferred(store, 2000));
  TEST_ASSERT_TRUE(transport.requiresZhiyunService(store, 2000));

  // Putting Zhiyun #1 in cooldown switches preference to Zhiyun #2.
  transport.noteNodeUnavailable(42, 2000, 10000);
  TEST_ASSERT_TRUE(transport.isNodeInCooldown(42, 3000));
  TEST_ASSERT_EQUAL_UINT32(43, transport.preferred(store, 3000));
  TEST_ASSERT_TRUE(transport.requiresZhiyunService(store, 3000));

  // If all Zhiyun nodes are unavailable/cooled-down, fall back to Aputure.
  transport.noteNodeUnavailable(43, 3000, 10000);
  TEST_ASSERT_TRUE(transport.zhiyunFallbackActive(store, 3500));
  TEST_ASSERT_EQUAL_UINT32(41, transport.preferred(store, 3500));
  TEST_ASSERT_FALSE(transport.requiresZhiyunService(store, 3500));

  // Clear cooldowns and verify the 7 s wait timeout also falls back to Aputure.
  transport.clearNodeCooldown(42);
  transport.clearNodeCooldown(43);
  TEST_ASSERT_FALSE(transport.zhiyunFallbackActive(store, 7999));
  TEST_ASSERT_TRUE(transport.zhiyunFallbackActive(store, 8000));
  TEST_ASSERT_EQUAL_UINT32(41, transport.preferred(store, 8000));
  TEST_ASSERT_FALSE(transport.requiresZhiyunService(store, 8000));

  // Connected Zhiyun proxy satisfies remaining Aputure + Zhiyun users.
  transport.noteConnected("aa:bb:cc:dd:ee:42", true, 9000);
  TEST_ASSERT_TRUE(transport.connected());
  TEST_ASSERT_EQUAL_STRING("aa:bb:cc:dd:ee:42", transport.connectedAddress());
  TEST_ASSERT_TRUE(transport.connectedSatisfies(store, 9000));
  transport.release(42);
  transport.release(43);
  TEST_ASSERT_TRUE(transport.connectedSatisfies(store, 9500));
}

void test_device_manager_priority_lru_motion_protection_and_drop_grace() {
  struct MotionFakeDriver final : public FakeDriver {
    explicit MotionFakeDriver(studio::DriverId id) : FakeDriver(id) {}
    bool motionActive = false;
    studio::DeviceRuntimeState runtimeState(
        studio::InstanceId id) const override {
      studio::DeviceRuntimeState state = FakeDriver::runtimeState(id);
      state.motionActive = motionActive;
      return state;
    }
  };

  MemoryBackend backend;
  MotionFakeDriver sharkDriver(studio::DriverId::SharkNanoII);
  FakeDriver canonDriver(studio::DriverId::CanonBle);
  FakeDriver phoneDriver(studio::DriverId::PhoneCamera);
  FakeDriver tascamDriver(studio::DriverId::TascamX8);
  FakeDriver goproDriver(studio::DriverId::GoPro);
  studio::DeviceDriver* drivers[] = {&sharkDriver, &canonDriver, &phoneDriver,
                                     &tascamDriver, &goproDriver};
  studio::DeviceManager manager(backend, drivers, 5);
  TEST_ASSERT_TRUE(manager.begin());
  manager.setOwnerlessDropGraceMs(7000);

  studio::InstanceId sharkId = 0, canonId = 0, phoneId = 0, tascamId = 0,
                     goproId = 0;
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(studio::RegistryStatus::Ok),
      static_cast<int>(
          manager.add(studio::DriverId::SharkNanoII, "Slider", sharkId)));
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(studio::RegistryStatus::Ok),
      static_cast<int>(
          manager.add(studio::DriverId::CanonBle, "Canon", canonId)));
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(studio::RegistryStatus::Ok),
      static_cast<int>(
          manager.add(studio::DriverId::PhoneCamera, "Phone", phoneId)));
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(studio::RegistryStatus::Ok),
      static_cast<int>(
          manager.add(studio::DriverId::TascamX8, "Tascam", tascamId)));
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(studio::RegistryStatus::Ok),
      static_cast<int>(manager.add(studio::DriverId::GoPro, "GoPro", goproId)));

  // Activate 4 BLE slots: Tascam (oldest, Tier 4), Canon (Tier 3), Shark
  // (Tier 3), Phone (newest, Tier 2).
  const studio::InstanceId four[] = {tascamId, canonId, sharkId, phoneId};
  for (studio::InstanceId id : four) {
    TEST_ASSERT_TRUE(manager.acquire(id, studio::ConnectionOwner::Foreground));
    manager.loop(100);
    manager.release(id, studio::ConnectionOwner::Foreground);
  }
  TEST_ASSERT_EQUAL_UINT32(4, manager.bleSlotCount());

  // Even though Phone is newest, Tier 2 peripheral evicts before older Tier 3/4.
  TEST_ASSERT_TRUE(manager.acquire(goproId, studio::ConnectionOwner::Foreground));
  manager.loop(200);
  manager.release(goproId, studio::ConnectionOwner::Foreground);
  TEST_ASSERT_FALSE(manager.isActive(phoneId));
  TEST_ASSERT_TRUE(manager.isActive(tascamId));
  TEST_ASSERT_TRUE(manager.isActive(canonId));
  TEST_ASSERT_TRUE(manager.isActive(sharkId));

  // Put GoPro (newest) into sleeping retainWhileDisconnected (Tier 1): it must
  // evict before older live Canon/Shark/Tascam.
  goproDriver.forceDisconnected = true;
  goproDriver.intentionalOffline = true;
  TEST_ASSERT_TRUE(manager.acquire(phoneId, studio::ConnectionOwner::Foreground));
  manager.loop(300);
  manager.release(phoneId, studio::ConnectionOwner::Foreground);
  TEST_ASSERT_FALSE(manager.isActive(goproId));
  TEST_ASSERT_TRUE(manager.isActive(canonId));
  TEST_ASSERT_TRUE(manager.isActive(sharkId));
  TEST_ASSERT_TRUE(manager.isActive(tascamId));

  // Protect Shark with motionActive: even when oldest, Shark is NEVER evicted
  // and manual disconnect requires confirmation.
  sharkDriver.motionActive = true;
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(studio::CommandStatus::ConfirmationRequired),
      static_cast<int>(manager.disconnect(sharkId, false)));
  // Make Phone active? Evict Phone first, then acquire GoPro again so Phone
  // leaves and check Shark vs Canon next.
  goproDriver.forceDisconnected = false;
  goproDriver.intentionalOffline = false;
  TEST_ASSERT_TRUE(manager.acquire(goproId, studio::ConnectionOwner::Foreground));
  manager.loop(400);
  manager.release(goproId, studio::ConnectionOwner::Foreground);
  TEST_ASSERT_FALSE(manager.isActive(phoneId));
  TEST_ASSERT_TRUE(manager.isActive(sharkId));

  // Bounded 7 s transient-drop grace: recover within grace stays active,
  // sustained drop past 7 s parks cleanly.
  canonDriver.forceDisconnected = true;
  manager.loop(1000);
  TEST_ASSERT_TRUE(manager.isActive(canonId));
  manager.loop(6000);
  TEST_ASSERT_TRUE(manager.isActive(canonId));
  canonDriver.forceDisconnected = false;
  manager.loop(6500);
  TEST_ASSERT_TRUE(manager.isActive(canonId));

  canonDriver.forceDisconnected = true;
  manager.loop(10000);
  TEST_ASSERT_TRUE(manager.isActive(canonId));
  manager.loop(16999);
  TEST_ASSERT_TRUE(manager.isActive(canonId));
  manager.loop(17000);
  TEST_ASSERT_FALSE(manager.isActive(canonId));

  // Multi-pop (up to 4 commands per tick) + untracked UI commands never evict
  // tracked SceneRunner results from DeviceResultQueue.
  sharkDriver.motionActive = false;
  sharkDriver.dispatchCount = 0;
  studio::DeviceCommand cmd;
  cmd.instanceId = sharkId;
  cmd.type = studio::CommandType::Refresh;
  uint32_t trackedIds[4] = {};
  for (size_t i = 0; i < 4; ++i) {
    TEST_ASSERT_TRUE(manager.enqueue(cmd, &trackedIds[i]));
  }
  manager.loop(18000);
  TEST_ASSERT_EQUAL_INT(4, sharkDriver.dispatchCount);

  // Flood 20 untracked UI commands while tracked results sit unread.
  for (size_t i = 0; i < 20; ++i) {
    TEST_ASSERT_TRUE(manager.enqueue(cmd));
    manager.loop(18001 + static_cast<uint32_t>(i));
  }
  for (uint32_t id : trackedIds) {
    studio::CommandResult res;
    TEST_ASSERT_TRUE(manager.takeResult(id, res));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(studio::CommandStatus::Succeeded),
                          static_cast<int>(res.status));
  }
}
