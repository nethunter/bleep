#include "devices/home_assistant/protocol.h"

#include <cstdio>
#include <cstring>

namespace home_assistant {
namespace {

bool begins(const char* value, const char* prefix) {
  return value != nullptr &&
         std::strncmp(value, prefix, std::strlen(prefix)) == 0;
}

char lowerAscii(char value) {
  if (value >= 'A' && value <= 'Z') return value + ('a' - 'A');
  return value;
}

bool containsIgnoringCase(const char* value, const char* query) {
  if (query == nullptr || query[0] == '\0') return true;
  if (value == nullptr) return false;
  for (const char* candidate = value; *candidate != '\0'; ++candidate) {
    const char* left = candidate;
    const char* right = query;
    while (*left != '\0' && *right != '\0' &&
           lowerAscii(*left) == lowerAscii(*right)) {
      ++left;
      ++right;
    }
    if (*right == '\0') return true;
  }
  return false;
}

}  // namespace

studio::HomeAssistantDomain domainFromEntityId(const char* entityId) {
  if (begins(entityId, "light.")) return studio::HomeAssistantDomain::Light;
  if (begins(entityId, "switch.")) return studio::HomeAssistantDomain::Switch;
  if (begins(entityId, "input_boolean.")) {
    return studio::HomeAssistantDomain::InputBoolean;
  }
  if (begins(entityId, "button.")) return studio::HomeAssistantDomain::Button;
  if (begins(entityId, "scene.")) return studio::HomeAssistantDomain::Scene;
  if (begins(entityId, "script.")) return studio::HomeAssistantDomain::Script;
  return studio::HomeAssistantDomain::None;
}

const char* domainName(studio::HomeAssistantDomain domain) {
  switch (domain) {
    case studio::HomeAssistantDomain::Light: return "light";
    case studio::HomeAssistantDomain::Switch: return "switch";
    case studio::HomeAssistantDomain::InputBoolean: return "input_boolean";
    case studio::HomeAssistantDomain::Button: return "button";
    case studio::HomeAssistantDomain::Scene: return "scene";
    case studio::HomeAssistantDomain::Script: return "script";
    case studio::HomeAssistantDomain::None: return "";
  }
  return "";
}

bool isStatefulDomain(studio::HomeAssistantDomain domain) {
  return domain == studio::HomeAssistantDomain::Light ||
         domain == studio::HomeAssistantDomain::Switch ||
         domain == studio::HomeAssistantDomain::InputBoolean;
}

bool supportedEntityId(const char* entityId) {
  const studio::HomeAssistantDomain domain = domainFromEntityId(entityId);
  if (domain == studio::HomeAssistantDomain::None) return false;
  const char* dot = std::strchr(entityId, '.');
  return dot != nullptr && dot[1] != '\0' && std::strchr(dot + 1, '.') == nullptr;
}

bool matchesEntitySearch(const char* entityId, const char* friendlyName,
                         const char* query) {
  return containsIgnoringCase(entityId, query) ||
         containsIgnoringCase(friendlyName, query);
}

const char* serviceFor(studio::HomeAssistantDomain domain,
                       studio::CommandType command) {
  if (command == studio::CommandType::TurnOn &&
      (domain == studio::HomeAssistantDomain::Light ||
       domain == studio::HomeAssistantDomain::Switch ||
       domain == studio::HomeAssistantDomain::InputBoolean)) {
    return "turn_on";
  }
  if (command == studio::CommandType::TurnOff &&
      (domain == studio::HomeAssistantDomain::Light ||
       domain == studio::HomeAssistantDomain::Switch ||
       domain == studio::HomeAssistantDomain::InputBoolean)) {
    return "turn_off";
  }
  if (command == studio::CommandType::Press &&
      domain == studio::HomeAssistantDomain::Button) {
    return "press";
  }
  if (command == studio::CommandType::Activate &&
      (domain == studio::HomeAssistantDomain::Scene ||
       domain == studio::HomeAssistantDomain::Script)) {
    return "turn_on";
  }
  return nullptr;
}

bool commandSupported(studio::HomeAssistantDomain domain,
                      studio::CommandType command) {
  return serviceFor(domain, command) != nullptr;
}

bool buildAuth(char* output, size_t capacity, const char* token) {
  if (output == nullptr || capacity == 0 || token == nullptr || token[0] == '\0' ||
      std::strchr(token, '"') != nullptr || std::strchr(token, '\\') != nullptr) {
    return false;
  }
  const int written = std::snprintf(
      output, capacity, "{\"type\":\"auth\",\"access_token\":\"%s\"}", token);
  return written > 0 && static_cast<size_t>(written) < capacity;
}

bool buildServiceCall(char* output, size_t capacity, uint32_t id,
                      studio::HomeAssistantDomain domain,
                      studio::CommandType command, const char* entityId) {
  const char* service = serviceFor(domain, command);
  const char* domainText = domainName(domain);
  if (output == nullptr || capacity == 0 || service == nullptr ||
      !supportedEntityId(entityId)) {
    return false;
  }
  const int written = std::snprintf(
      output, capacity,
      "{\"id\":%lu,\"type\":\"call_service\",\"domain\":\"%s\","
      "\"service\":\"%s\",\"target\":{\"entity_id\":\"%s\"}}",
      static_cast<unsigned long>(id), domainText, service, entityId);
  return written > 0 && static_cast<size_t>(written) < capacity;
}

namespace {

class JsonCursor {
 public:
  JsonCursor(const char* data, size_t length)
      : data_(data), length_(length), pos_(0) {}

  void skipWs() {
    while (pos_ < length_) {
      const char c = data_[pos_];
      if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
        ++pos_;
      } else {
        break;
      }
    }
  }

  bool consume(char expected) {
    skipWs();
    if (pos_ < length_ && data_[pos_] == expected) {
      ++pos_;
      return true;
    }
    return false;
  }

  char peek() {
    skipWs();
    return pos_ < length_ ? data_[pos_] : '\0';
  }

  bool readString(char* out, size_t capacity) {
    skipWs();
    if (pos_ >= length_ || data_[pos_] != '"') return false;
    ++pos_;
    size_t written = 0;
    while (pos_ < length_) {
      char c = data_[pos_++];
      if (c == '"') {
        if (out != nullptr && capacity > 0) out[written] = '\0';
        return true;
      }
      if (c == '\\') {
        if (pos_ >= length_) return false;
        const char esc = data_[pos_++];
        switch (esc) {
          case '"': c = '"'; break;
          case '\\': c = '\\'; break;
          case '/': c = '/'; break;
          case 'b': c = '\b'; break;
          case 'f': c = '\f'; break;
          case 'n': c = '\n'; break;
          case 'r': c = '\r'; break;
          case 't': c = '\t'; break;
          case 'u':
            if (pos_ + 4 > length_) return false;
            pos_ += 4;
            c = '?';
            break;
          default:
            c = esc;
            break;
        }
      }
      if (out != nullptr && capacity > 0 && written + 1 < capacity) {
        out[written++] = c;
      }
    }
    return false;
  }

  bool readUint32(uint32_t& out) {
    skipWs();
    if (pos_ >= length_ || data_[pos_] < '0' || data_[pos_] > '9') return false;
    uint32_t value = 0;
    while (pos_ < length_ && data_[pos_] >= '0' && data_[pos_] <= '9') {
      value = value * 10u + static_cast<uint32_t>(data_[pos_] - '0');
      ++pos_;
    }
    out = value;
    return true;
  }

  bool readBool(bool& out) {
    skipWs();
    if (pos_ + 4 <= length_ && std::memcmp(data_ + pos_, "true", 4) == 0) {
      pos_ += 4;
      out = true;
      return true;
    }
    if (pos_ + 5 <= length_ && std::memcmp(data_ + pos_, "false", 5) == 0) {
      pos_ += 5;
      out = false;
      return true;
    }
    return false;
  }

  bool skipValue() {
    skipWs();
    if (pos_ >= length_) return false;
    const char first = data_[pos_];
    if (first == '"') return readString(nullptr, 0);
    if (first == '{' || first == '[') {
      uint32_t depth = 0;
      while (pos_ < length_) {
        const char c = data_[pos_];
        if (c == '"') {
          if (!readString(nullptr, 0)) return false;
          continue;
        }
        ++pos_;
        if (c == '{' || c == '[') {
          ++depth;
        } else if (c == '}' || c == ']') {
          if (depth == 0) return false;
          --depth;
          if (depth == 0) return true;
        }
      }
      return false;
    }
    // Primitive (number, true, false, null).
    while (pos_ < length_) {
      const char c = data_[pos_];
      if (c == ',' || c == '}' || c == ']' || c == ' ' || c == '\t' ||
          c == '\r' || c == '\n') {
        return true;
      }
      ++pos_;
    }
    return true;
  }

 private:
  const char* data_;
  size_t length_;
  size_t pos_;
};

bool parseStateObject(JsonCursor& cursor, ParsedWsMessage& out) {
  if (cursor.peek() != '{') return cursor.skipValue();
  cursor.consume('{');
  if (cursor.consume('}')) return true;
  while (true) {
    char key[32] = "";
    if (!cursor.readString(key, sizeof(key)) || !cursor.consume(':')) {
      return false;
    }
    if (std::strcmp(key, "state") == 0 && cursor.peek() == '"') {
      if (!cursor.readString(out.state, sizeof(out.state))) return false;
      out.hasState = true;
    } else if (std::strcmp(key, "entity_id") == 0 && cursor.peek() == '"' &&
               out.entityId[0] == '\0') {
      if (!cursor.readString(out.entityId, sizeof(out.entityId))) return false;
    } else {
      if (!cursor.skipValue()) return false;
    }
    if (cursor.consume(',')) continue;
    return cursor.consume('}');
  }
}

bool parseTriggerOrDataObject(JsonCursor& cursor, ParsedWsMessage& out) {
  if (cursor.peek() != '{') return cursor.skipValue();
  cursor.consume('{');
  if (cursor.consume('}')) return true;
  while (true) {
    char key[32] = "";
    if (!cursor.readString(key, sizeof(key)) || !cursor.consume(':')) {
      return false;
    }
    if (std::strcmp(key, "entity_id") == 0 && cursor.peek() == '"') {
      if (!cursor.readString(out.entityId, sizeof(out.entityId))) return false;
    } else if (std::strcmp(key, "to_state") == 0 ||
               std::strcmp(key, "new_state") == 0) {
      if (!parseStateObject(cursor, out)) return false;
    } else {
      if (!cursor.skipValue()) return false;
    }
    if (cursor.consume(',')) continue;
    return cursor.consume('}');
  }
}

bool parseVariablesObject(JsonCursor& cursor, ParsedWsMessage& out) {
  if (cursor.peek() != '{') return cursor.skipValue();
  cursor.consume('{');
  if (cursor.consume('}')) return true;
  while (true) {
    char key[32] = "";
    if (!cursor.readString(key, sizeof(key)) || !cursor.consume(':')) {
      return false;
    }
    if (std::strcmp(key, "trigger") == 0) {
      if (!parseTriggerOrDataObject(cursor, out)) return false;
    } else {
      if (!cursor.skipValue()) return false;
    }
    if (cursor.consume(',')) continue;
    return cursor.consume('}');
  }
}

bool parseEventObject(JsonCursor& cursor, ParsedWsMessage& out) {
  if (cursor.peek() != '{') return cursor.skipValue();
  cursor.consume('{');
  if (cursor.consume('}')) return true;
  while (true) {
    char key[32] = "";
    if (!cursor.readString(key, sizeof(key)) || !cursor.consume(':')) {
      return false;
    }
    if (std::strcmp(key, "variables") == 0) {
      if (!parseVariablesObject(cursor, out)) return false;
    } else if (std::strcmp(key, "data") == 0) {
      if (!parseTriggerOrDataObject(cursor, out)) return false;
    } else {
      if (!cursor.skipValue()) return false;
    }
    if (cursor.consume(',')) continue;
    return cursor.consume('}');
  }
}

}  // namespace

bool parseWsMessage(const char* payload, size_t length, ParsedWsMessage& out) {
  out = ParsedWsMessage{};
  if (payload == nullptr || length == 0) return false;
  JsonCursor cursor(payload, length);
  if (!cursor.consume('{')) return false;
  if (cursor.consume('}')) return false;
  while (true) {
    char key[32] = "";
    if (!cursor.readString(key, sizeof(key)) || !cursor.consume(':')) {
      return false;
    }
    if (std::strcmp(key, "type") == 0 && cursor.peek() == '"') {
      char typeText[24] = "";
      if (!cursor.readString(typeText, sizeof(typeText))) return false;
      if (std::strcmp(typeText, "auth_required") == 0) {
        out.type = WsMessageType::AuthRequired;
      } else if (std::strcmp(typeText, "auth_ok") == 0) {
        out.type = WsMessageType::AuthOk;
      } else if (std::strcmp(typeText, "auth_invalid") == 0) {
        out.type = WsMessageType::AuthInvalid;
      } else if (std::strcmp(typeText, "result") == 0) {
        out.type = WsMessageType::Result;
      } else if (std::strcmp(typeText, "event") == 0) {
        out.type = WsMessageType::Event;
      }
    } else if (std::strcmp(key, "id") == 0) {
      uint32_t id = 0;
      if (!cursor.readUint32(id)) {
        if (!cursor.skipValue()) return false;
      } else {
        out.id = id;
      }
    } else if (std::strcmp(key, "success") == 0) {
      bool success = false;
      if (!cursor.readBool(success)) {
        if (!cursor.skipValue()) return false;
      } else {
        out.success = success;
      }
    } else if (std::strcmp(key, "event") == 0) {
      if (!parseEventObject(cursor, out)) return false;
    } else {
      if (!cursor.skipValue()) return false;
    }
    if (cursor.consume(',')) continue;
    return cursor.consume('}') && out.type != WsMessageType::Unknown;
  }
}

}  // namespace home_assistant
