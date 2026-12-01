#pragma once

#include "core/device_types.h"

namespace studio {

struct CommandTrait {
  CommandType type = CommandType::Refresh;
  uint32_t requiredMask = 0;
  bool sceneAllowed = false;
  bool idempotent = false;
  bool blindToggle = false;
  bool parallelSafe = false;
  uint32_t timeoutMs = CONFIG_SCENE_ACTION_TIMEOUT_MS;

  constexpr CommandTrait() = default;
  constexpr CommandTrait(CommandType commandType, uint32_t capabilities,
                         bool allowed, bool isIdempotent = false,
                         bool isBlindToggle = false,
                         bool isParallelSafe = false,
                         uint32_t actionTimeoutMs =
                             CONFIG_SCENE_ACTION_TIMEOUT_MS)
      : type(commandType),
        requiredMask(capabilities),
        sceneAllowed(allowed),
        idempotent(isIdempotent),
        blindToggle(isBlindToggle),
        parallelSafe(isParallelSafe),
        timeoutMs(actionTimeoutMs) {}
};

const CommandTrait* commandTrait(CommandType type);
bool commandAllowedInScene(CommandType type);
uint32_t requiredCapabilities(CommandType type);
bool commandIdempotent(CommandType type);
bool commandBlindToggle(CommandType type);
bool commandParallelSafe(CommandType type);
uint32_t commandTimeoutMs(DriverId driverId, CommandType type);

}  // namespace studio
