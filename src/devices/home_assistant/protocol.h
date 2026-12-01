#pragma once

#include <cstddef>
#include <cstdint>

#include "core/device_types.h"

namespace home_assistant {

enum class WsMessageType : uint8_t {
  Unknown = 0,
  AuthRequired,
  AuthOk,
  AuthInvalid,
  Result,
  Event,
};

struct ParsedWsMessage {
  WsMessageType type = WsMessageType::Unknown;
  uint32_t id = 0;
  bool success = false;
  bool hasState = false;
  char entityId[studio::kHomeAssistantEntityIdCapacity] = "";
  char state[20] = "";
};

studio::HomeAssistantDomain domainFromEntityId(const char* entityId);
const char* domainName(studio::HomeAssistantDomain domain);
bool isStatefulDomain(studio::HomeAssistantDomain domain);
bool supportedEntityId(const char* entityId);
bool matchesEntitySearch(const char* entityId, const char* friendlyName,
                         const char* query);
const char* serviceFor(studio::HomeAssistantDomain domain,
                       studio::CommandType command);
bool commandSupported(studio::HomeAssistantDomain domain,
                      studio::CommandType command);

bool buildAuth(char* output, size_t capacity, const char* token);
bool buildServiceCall(char* output, size_t capacity, uint32_t id,
                      studio::HomeAssistantDomain domain,
                      studio::CommandType command, const char* entityId);
bool parseWsMessage(const char* payload, size_t length, ParsedWsMessage& out);

}  // namespace home_assistant
