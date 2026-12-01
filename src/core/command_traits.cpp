#include "core/command_traits.h"

namespace studio {
namespace {

constexpr uint32_t kCameraPowerTimeoutMs =
    CONFIG_SCENE_ACTION_TIMEOUT_MS < 10000u ? 10000u
                                            : CONFIG_SCENE_ACTION_TIMEOUT_MS;
constexpr uint32_t kInsta360TimeoutMs =
    CONFIG_SCENE_ACTION_TIMEOUT_MS < 10000u ? 10000u
                                            : CONFIG_SCENE_ACTION_TIMEOUT_MS;

constexpr CommandTrait kTraits[] = {
    {CommandType::RecordTrigger, capabilityBit(Capability::RecordTrigger), true,
     /*idempotent=*/false, /*blindToggle=*/true, /*parallelSafe=*/true},
    {CommandType::RecordStart, capabilityBit(Capability::RecordStart), true,
     /*idempotent=*/true, /*blindToggle=*/false, /*parallelSafe=*/true},
    {CommandType::RecordStop, capabilityBit(Capability::RecordStop), true,
     /*idempotent=*/true, /*blindToggle=*/false, /*parallelSafe=*/true},
    {CommandType::TurnOn, capabilityBit(Capability::TurnOn), true,
     /*idempotent=*/true, /*blindToggle=*/false, /*parallelSafe=*/true},
    {CommandType::TurnOff, capabilityBit(Capability::TurnOff), true,
     /*idempotent=*/true, /*blindToggle=*/false, /*parallelSafe=*/true},
    {CommandType::Press, capabilityBit(Capability::Press), true,
     /*idempotent=*/false, /*blindToggle=*/true, /*parallelSafe=*/true},
    {CommandType::Activate, capabilityBit(Capability::Activate), true,
     /*idempotent=*/false, /*blindToggle=*/true, /*parallelSafe=*/true},
    {CommandType::SetLightCct, capabilityBit(Capability::SetLightCct), true,
     /*idempotent=*/true, /*blindToggle=*/false, /*parallelSafe=*/true},
    {CommandType::SetLightRgb, capabilityBit(Capability::SetLightRgb), true,
     /*idempotent=*/true, /*blindToggle=*/false, /*parallelSafe=*/true},
    {CommandType::SetLightCctAndOn,
     capabilityBit(Capability::SetLightCct) |
         capabilityBit(Capability::TurnOn),
     true, /*idempotent=*/true, /*blindToggle=*/false, /*parallelSafe=*/true},
    {CommandType::SetLightRgbAndOn,
     capabilityBit(Capability::SetLightRgb) |
         capabilityBit(Capability::TurnOn),
     true, /*idempotent=*/true, /*blindToggle=*/false, /*parallelSafe=*/true},
    {CommandType::KeypointGo, capabilityBit(Capability::Keypoints), true,
     /*idempotent=*/true, /*blindToggle=*/false, /*parallelSafe=*/true},
    {CommandType::SetRunState, capabilityBit(Capability::RunControl), true,
     /*idempotent=*/true, /*blindToggle=*/false, /*parallelSafe=*/true},
    {CommandType::StopMotion, capabilityBit(Capability::RunControl), true,
     /*idempotent=*/true, /*blindToggle=*/false, /*parallelSafe=*/true},
    {CommandType::CameraPowerOn,
     capabilityBit(Capability::Link) |
         capabilityBit(Capability::RecordingState),
     true, /*idempotent=*/true, /*blindToggle=*/false, /*parallelSafe=*/true,
     kCameraPowerTimeoutMs},
    {CommandType::CameraPowerOff,
     capabilityBit(Capability::Link) |
         capabilityBit(Capability::RecordingState),
     true, /*idempotent=*/true, /*blindToggle=*/false, /*parallelSafe=*/true,
     kCameraPowerTimeoutMs},
};

}  // namespace

const CommandTrait* commandTrait(CommandType type) {
  for (const CommandTrait& trait : kTraits) {
    if (trait.type == type) {
      return &trait;
    }
  }
  return nullptr;
}

bool commandAllowedInScene(CommandType type) {
  const CommandTrait* trait = commandTrait(type);
  return trait != nullptr && trait->sceneAllowed;
}

uint32_t requiredCapabilities(CommandType type) {
  const CommandTrait* trait = commandTrait(type);
  return trait != nullptr ? trait->requiredMask : 0;
}

bool commandIdempotent(CommandType type) {
  const CommandTrait* trait = commandTrait(type);
  return trait != nullptr && trait->idempotent;
}

bool commandBlindToggle(CommandType type) {
  const CommandTrait* trait = commandTrait(type);
  return trait != nullptr && trait->blindToggle;
}

bool commandParallelSafe(CommandType type) {
  const CommandTrait* trait = commandTrait(type);
  return trait != nullptr && trait->parallelSafe;
}

uint32_t commandTimeoutMs(DriverId driverId, CommandType type) {
  const CommandTrait* trait = commandTrait(type);
  uint32_t timeout =
      trait != nullptr ? trait->timeoutMs : CONFIG_SCENE_ACTION_TIMEOUT_MS;
  if ((driverId == DriverId::Insta360 || driverId == DriverId::Insta360Mini) &&
      timeout < kInsta360TimeoutMs) {
    timeout = kInsta360TimeoutMs;
  }
  return timeout;
}

}  // namespace studio
