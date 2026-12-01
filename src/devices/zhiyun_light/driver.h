#pragma once

#include "core/device_driver.h"
#include "devices/zhiyun_light/client.h"

namespace studio {

class ZhiyunLightDriver : public DeviceDriver {
 public:
  DriverId driverId() const override { return DriverId::ZhiyunLight; }
  BleSlotKey bleSlotKey(const DeviceRecord&) const override {
    return {DriverId::PanelOwnedMesh, 1};
  }
  InstanceProfile instanceProfile(
      const DeviceRecord& record,
      const InstanceProfile& catalogProfile) const override;
  bool activate(const DeviceRecord& record) override;
  bool resume(const DeviceRecord& record) override;
  void deactivate(InstanceId instanceId) override;
  void loop() override;
  CommandStatus dispatch(const DeviceCommand& command) override;
  void cancelPendingCommand(InstanceId instanceId) override;
  DeviceRuntimeState runtimeState(InstanceId instanceId) const override;
  const void* specializedState(InstanceId instanceId) const override;
  bool lightControlState(InstanceId instanceId,
                         LightControlState& state) const override;
  void forgetPairing(const DeviceRecord& record) override;
  bool cancelOnboarding(const DeviceRecord& record) override;
  size_t onboardingCandidateCount(InstanceId instanceId) const override;
  bool onboardingCandidate(InstanceId instanceId, size_t index,
                           OnboardingCandidate& candidate) const override;
  bool selectOnboardingCandidate(InstanceId instanceId,
                                 uint32_t token) override;
  void preferSkipPeer(InstanceId instanceId,
                      const char* bleAddress) override;
  bool consumePairingUpdate(InstanceId instanceId,
                            DeviceRecord& record) override;

 private:
  static constexpr size_t kMaxSessions = 4;
  struct Session {
    InstanceId instanceId = kInvalidInstanceId;
    DeviceRecord record;
    zhiyun_light::ZhiyunLightClient client;
    bool sharedGateway = false;
    bool gatewayAttached = false;
    uint32_t gatewayGeneration = 0xffffffffu;
    uint32_t gatewayAttachRetryAt = 0;
    uint32_t offlineRetryAt = 0;
    uint8_t offlineRetries = 0;
  };

  Session* find(InstanceId instanceId);
  const Session* find(InstanceId instanceId) const;
  bool migrateToSharedGateway(Session& session, const DeviceRecord& record);
  void pumpSharedBus(uint32_t now);
  Session* sessions_[kMaxSessions] = {};
  size_t sessionCount_ = 0;
  bool repositoryHeld_ = false;
  zhiyun_light::SharedGatewayCache sharedCache_;
  uint32_t sharedBusQuietUntilMs_ = 0;
  size_t sharedBusNextIndex_ = 0;
  bool sharedBusWasBusy_ = false;
};

}  // namespace studio
