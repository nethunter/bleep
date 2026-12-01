#include "devices/home_assistant/client.h"

#include <Arduino.h>
#include <cstring>
#include <new>

#include "core/preferences_store.h"
#include "devices/home_assistant/protocol.h"

#if ARDUINO_USB_CDC_ON_BOOT
#define HA_LOG Serial0
#else
#define HA_LOG Serial
#endif

#ifdef UI_SIMULATOR

namespace home_assistant {

HomeAssistantClient::~HomeAssistantClient() = default;

HomeAssistantClient::Session* HomeAssistantClient::sessionFor(
    studio::InstanceId instanceId) {
  for (auto& session : sessions_) if (session.instanceId == instanceId) return &session;
  return nullptr;
}
const HomeAssistantClient::Session* HomeAssistantClient::sessionFor(
    studio::InstanceId instanceId) const {
  for (const auto& session : sessions_) if (session.instanceId == instanceId) return &session;
  return nullptr;
}
bool HomeAssistantClient::activate(const studio::DeviceRecord& record) {
  if (sessionFor(record.instanceId) != nullptr) return true;
  for (auto& session : sessions_) {
    if (session.instanceId != studio::kInvalidInstanceId) continue;
    session.instanceId = record.instanceId;
    session.domain = record.homeAssistantDomain;
    std::strncpy(session.entityId, record.homeAssistantEntityId,
                 sizeof(session.entityId) - 1);
    session.state.present = true;
    session.state.available = true;
    session.state.stateKnown = isStatefulDomain(session.domain);
    std::strcpy(session.state.stateText,
                session.state.stateKnown ? "off" : "ready");
    ++sessionCount_;
    authenticated_ = subscribed_ = true;
    return true;
  }
  return false;
}
void HomeAssistantClient::deactivate(studio::InstanceId instanceId) {
  Session* session = sessionFor(instanceId);
  if (session != nullptr) { *session = Session{}; --sessionCount_; }
  if (sessionCount_ == 0) authenticated_ = subscribed_ = false;
}
void HomeAssistantClient::loop() {}
void HomeAssistantClient::pumpShutdown(uint32_t) {}
studio::CommandStatus HomeAssistantClient::dispatch(
    const studio::DeviceCommand& command) {
  Session* session = sessionFor(command.instanceId);
  if (session == nullptr || !commandSupported(session->domain, command.type)) {
    return studio::CommandStatus::Unsupported;
  }
  if (session->state.commandPending) return studio::CommandStatus::Busy;
  session->state.lastCommand = studio::CommandStatus::Succeeded;
  if (command.type == studio::CommandType::TurnOn ||
      command.type == studio::CommandType::TurnOff) {
    session->state.stateKnown = true;
    session->state.on = command.type == studio::CommandType::TurnOn;
    std::strcpy(session->state.stateText, session->state.on ? "on" : "off");
  }
  return studio::CommandStatus::Succeeded;
}
studio::DeviceRuntimeState HomeAssistantClient::runtimeState(
    studio::InstanceId instanceId) const {
  studio::DeviceRuntimeState out;
  const Session* session = sessionFor(instanceId);
  if (session == nullptr) return out;
  out.link = studio::LinkState::Connected;
  out.protocolReady = true;
  out.quality = session->state.stateKnown ? studio::StateQuality::Confirmed
                                          : studio::StateQuality::Unknown;
  out.commandPending = session->state.commandPending;
  return out;
}
const EntityState* HomeAssistantClient::entityState(
    studio::InstanceId instanceId) const {
  const Session* session = sessionFor(instanceId);
  return session != nullptr ? &session->state : nullptr;
}
void HomeAssistantClient::enqueueFrame(const uint8_t*, size_t) {}
void HomeAssistantClient::markWebsocketDisconnected() {}
bool HomeAssistantClient::acquireWifi() { return true; }
void HomeAssistantClient::releaseWifi() {}
bool HomeAssistantClient::connectRuntime() { return true; }
void HomeAssistantClient::disconnectRuntime() {}
void HomeAssistantClient::processMessage(const ParsedWsMessage&) {}
void HomeAssistantClient::rebuildSubscription() {}
void HomeAssistantClient::refreshInitialStates() {}
void HomeAssistantClient::startRestRefresh(Session&) {}
void HomeAssistantClient::pollRestResult() {}
void HomeAssistantClient::stopRestWorker() {}
void HomeAssistantClient::applyState(Session&, const char*) {}
void HomeAssistantClient::setFailure(studio::CommandStatus) {}
void HomeAssistantClient::setAuthInvalid() {}

}  // namespace home_assistant

#else

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WebSocketsClient.h>
#include <WiFi.h>
#include <esp_netif.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "wifi_station_cache.h"

namespace home_assistant {

struct RestRequest {
  studio::InstanceId instanceId = studio::kInvalidInstanceId;
  uint32_t generation = 0;
  char url[studio::kHomeAssistantUrlCapacity +
           studio::kHomeAssistantEntityIdCapacity + 16] = "";
  char auth[studio::kHomeAssistantTokenCapacity + 8] = "";
};

struct RestResult {
  studio::InstanceId instanceId = studio::kInvalidInstanceId;
  uint32_t generation = 0;
  int httpStatus = 0;
  bool valid = false;
  bool notFound = false;
  bool authError = false;
  char state[20] = "";
};

struct RestWorkerContext {
  SemaphoreHandle_t mutex = nullptr;
  SemaphoreHandle_t wakeSem = nullptr;
  bool shutdown = false;
  bool taskRunning = false;
  bool requestPending = false;
  bool resultReady = false;
  RestRequest request;
  RestResult result;
};

namespace {

HomeAssistantClient* activeClient = nullptr;
WebSocketsClient* websocket = nullptr;

uint32_t nowMs() { return millis(); }

uint32_t scheduleDeadline(uint32_t now, uint32_t delayMs) {
  const uint32_t target = now + delayMs;
  return target == 0 ? 1u : target;
}

bool deadlineReached(uint32_t now, uint32_t deadline) {
  return deadline == 0 || static_cast<int32_t>(now - deadline) >= 0;
}

void markStateUnknown(EntityState& state) {
  state.present = true;
  state.available = true;
  state.stateKnown = false;
  std::strcpy(state.stateText, "unknown");
}

bool parseEndpoint(const char* url, char* host, size_t hostCapacity,
                   uint16_t& port) {
  if (!studio::validLocalHomeAssistantUrl(url)) return false;
  const char* start = url + 7;
  const char* slash = std::strchr(start, '/');
  const char* end = slash != nullptr ? slash : start + std::strlen(start);
  const char* colon = nullptr;
  for (const char* cursor = start; cursor < end; ++cursor) {
    if (*cursor == ':') colon = cursor;
  }
  const char* hostEnd = colon != nullptr ? colon : end;
  const size_t length = static_cast<size_t>(hostEnd - start);
  if (length == 0 || length >= hostCapacity) return false;
  std::memcpy(host, start, length);
  host[length] = '\0';
  port = 8123;
  if (colon != nullptr) {
    const long parsed = std::strtol(colon + 1, nullptr, 10);
    if (parsed <= 0 || parsed > 65535) return false;
    port = static_cast<uint16_t>(parsed);
  }
  return true;
}

// Deferred station shutdown shared by every client instance (see
// HomeAssistantClient::pumpShutdown).
bool wifiShutdownPending = false;
uint32_t wifiShutdownStartedMs = 0;
constexpr uint32_t kWifiShutdownSettleMs = 250;
constexpr uint32_t kWifiShutdownTimeoutMs = 2000;
constexpr uint32_t kRestWorkerIdleExitMs = 3000;
constexpr uint32_t kRestWorkerStackBytes = 4096;

void destroyRestWorker(RestWorkerContext* ctx) {
  if (ctx == nullptr) return;
  if (ctx->wakeSem != nullptr) vSemaphoreDelete(ctx->wakeSem);
  if (ctx->mutex != nullptr) vSemaphoreDelete(ctx->mutex);
  delete ctx;
}

void restWorkerTask(void* arg) {
  auto* ctx = static_cast<RestWorkerContext*>(arg);
  while (true) {
    xSemaphoreTake(ctx->wakeSem, pdMS_TO_TICKS(kRestWorkerIdleExitMs));
    xSemaphoreTake(ctx->mutex, portMAX_DELAY);
    if (ctx->shutdown) {
      ctx->taskRunning = false;
      xSemaphoreGive(ctx->mutex);
      destroyRestWorker(ctx);
      vTaskDelete(nullptr);
      return;
    }
    if (!ctx->requestPending) {
      // Return the worker stack to the heap once idle.
      ctx->taskRunning = false;
      xSemaphoreGive(ctx->mutex);
      vTaskDelete(nullptr);
      return;
    }
    xSemaphoreGive(ctx->mutex);

    // ctx->request is immutable while requestPending is true.
    RestResult result;
    result.instanceId = ctx->request.instanceId;
    result.generation = ctx->request.generation;
    HTTPClient http;
    http.setConnectTimeout(1500);
    http.setTimeout(1500);
    if (http.begin(ctx->request.url)) {
      http.addHeader("Authorization", ctx->request.auth);
      result.httpStatus = http.GET();
      if (result.httpStatus == 200) {
        // Filter only the top-level "state" string so bulky RGB light
        // attributes never bloat the JSON document.
        JsonDocument filter;
        filter["state"] = true;
        JsonDocument doc;
        const DeserializationError error = deserializeJson(
            doc, http.getStream(), DeserializationOption::Filter(filter));
        const char* state = error == DeserializationError::Ok
                                ? doc["state"].as<const char*>()
                                : nullptr;
        if (state != nullptr) {
          result.valid = true;
          std::strncpy(result.state, state, sizeof(result.state) - 1);
          result.state[sizeof(result.state) - 1] = '\0';
        }
      } else if (result.httpStatus == 404) {
        result.notFound = true;
      } else if (result.httpStatus == 401 || result.httpStatus == 403) {
        result.authError = true;
      }
      http.end();
    }

    xSemaphoreTake(ctx->mutex, portMAX_DELAY);
    if (ctx->shutdown) {
      ctx->taskRunning = false;
      xSemaphoreGive(ctx->mutex);
      destroyRestWorker(ctx);
      vTaskDelete(nullptr);
      return;
    }
    ctx->result = result;
    ctx->requestPending = false;
    ctx->resultReady = true;
    xSemaphoreGive(ctx->mutex);
  }
}

void websocketEvent(WStype_t type, uint8_t* payload, size_t length) {
  if (activeClient == nullptr) return;
  if (type == WStype_TEXT) {
    activeClient->enqueueFrame(payload, length);
  } else if (type == WStype_DISCONNECTED) {
    activeClient->markWebsocketDisconnected();
  }
}

}  // namespace

HomeAssistantClient::~HomeAssistantClient() { disconnectRuntime(); }

void HomeAssistantClient::pumpShutdown(uint32_t nowMs) {
  if (!wifiShutdownPending ||
      nowMs - wifiShutdownStartedMs < kWifiShutdownSettleMs) {
    return;
  }
  if (WiFi.status() == WL_CONNECTED &&
      nowMs - wifiShutdownStartedMs < kWifiShutdownTimeoutMs) {
    return;
  }
  WiFi.mode(WIFI_OFF);
  wifiShutdownPending = false;
}

HomeAssistantClient::Session* HomeAssistantClient::sessionFor(
    studio::InstanceId instanceId) {
  for (auto& session : sessions_) {
    if (session.instanceId == instanceId) return &session;
  }
  return nullptr;
}

const HomeAssistantClient::Session* HomeAssistantClient::sessionFor(
    studio::InstanceId instanceId) const {
  for (const auto& session : sessions_) {
    if (session.instanceId == instanceId) return &session;
  }
  return nullptr;
}

bool HomeAssistantClient::activate(const studio::DeviceRecord& record) {
  if (!supportedEntityId(record.homeAssistantEntityId) ||
      record.homeAssistantDomain != domainFromEntityId(record.homeAssistantEntityId)) {
    return false;
  }
  if (sessionFor(record.instanceId) != nullptr) return true;
  for (auto& session : sessions_) {
    if (session.instanceId != studio::kInvalidInstanceId) continue;
    session.instanceId = record.instanceId;
    session.domain = record.homeAssistantDomain;
    std::strncpy(session.entityId, record.homeAssistantEntityId,
                 sizeof(session.entityId) - 1);
    session.state = {};
    ++sessionCount_;
    subscriptionDirty_ = true;
    if (authInvalid_) {
      // Allow re-attempting auth when a new activation occurs after credential
      // updates or reactivation.
      authInvalid_ = false;
    }
    if (!wifiStarted_ && !connectRuntime()) {
      *sessionFor(record.instanceId) = Session{};
      --sessionCount_;
      return false;
    }
    return true;
  }
  return false;
}

void HomeAssistantClient::deactivate(studio::InstanceId instanceId) {
  Session* session = sessionFor(instanceId);
  if (session == nullptr) return;
  if (restInFlight_ && restInFlightInstance_ == instanceId) {
    ++restGeneration_;
    restInFlight_ = false;
    restInFlightInstance_ = studio::kInvalidInstanceId;
    restConfirmingCommand_ = false;
  }
  *session = Session{};
  --sessionCount_;
  subscriptionDirty_ = true;
  if (sessionCount_ == 0) disconnectRuntime();
}

bool HomeAssistantClient::acquireWifi() {
  // A shutdown that has not reached WIFI_OFF yet simply becomes a rejoin; the
  // driver is still initialized, so no un-init/re-init cycle is paid.
  wifiShutdownPending = false;
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  WiFi.mode(WIFI_STA);
  // Keep the retained HA socket responsive while allowing the station radio
  // to enter modem sleep between access-point beacons.
  WiFi.setSleep(true);
  fastJoinAttempt_ =
      wifi_station_cache::begin(config_.wifiSsid, config_.wifiPassword);
  return true;
}

void HomeAssistantClient::releaseWifi() {
  // Stop DHCP, drop the association, and let pumpShutdown() turn the radio
  // off after a settle interval. Deinitializing immediately raced the tcpip
  // task ("wifi:timeout when WiFi un-init"), leaked heap, and left the
  // driver half-stopped.
  esp_netif_t* station = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if (station != nullptr) esp_netif_dhcpc_stop(station);
  WiFi.disconnect(false, false);
  wifiShutdownPending = true;
  wifiShutdownStartedMs = nowMs();
}

bool HomeAssistantClient::connectRuntime() {
  static studio::PreferencesHomeAssistantBackend backend;
  studio::HomeAssistantConfigStore store(backend);
  if (store.load(config_) != studio::ConfigLoadStatus::Loaded ||
      !config_.homeAssistantConfigured || !config_.wifiConfigured) {
    HA_LOG.println("ha event=config_unavailable");
    return false;
  }
  if (!acquireWifi()) return false;
  HA_LOG.printf("ha event=wifi_begin free_heap=%lu max_alloc=%lu fast=%u\n",
                static_cast<unsigned long>(ESP.getFreeHeap()),
                static_cast<unsigned long>(ESP.getMaxAllocHeap()),
                fastJoinAttempt_ ? 1u : 0u);
  wifiAssociated_ = false;
  wifiStarted_ = true;
  authInvalid_ = false;
  wifiStartedAtMs_ = nowMs();
  wifiDisconnectedAt_ = nowMs();
  retryAt_ = 0;
  return true;
}

void HomeAssistantClient::stopRestWorker() {
  ++restGeneration_;
  restInFlight_ = false;
  restInFlightInstance_ = studio::kInvalidInstanceId;
  restConfirmingCommand_ = false;
  if (restWorker_ == nullptr) return;
  RestWorkerContext* ctx = restWorker_;
  restWorker_ = nullptr;
  xSemaphoreTake(ctx->mutex, portMAX_DELAY);
  ctx->shutdown = true;
  const bool running = ctx->taskRunning;
  xSemaphoreGive(ctx->mutex);
  xSemaphoreGive(ctx->wakeSem);
  if (!running) {
    destroyRestWorker(ctx);
  }
}

void HomeAssistantClient::disconnectRuntime() {
  stopRestWorker();
  activeClient = nullptr;
  if (websocket != nullptr) {
    websocket->disconnect();
    delete websocket;
    websocket = nullptr;
  }
  releaseWifi();
  fastJoinAttempt_ = wifiAssociated_ = false;
  wifiStarted_ = websocketStarted_ = authenticated_ = subscribed_ = false;
  wifiDisconnectedAt_ = 0;
  subscriptionId_ = 0;
  messageHead_ = messageTail_ = 0;
  messageCount_.store(0, std::memory_order_relaxed);
  websocketDisconnected_ = false;
}

void HomeAssistantClient::enqueueFrame(const uint8_t* payload, size_t length) {
  if (payload == nullptr || length == 0) return;
  ParsedWsMessage parsed;
  if (!parseWsMessage(reinterpret_cast<const char*>(payload), length, parsed)) {
    ++droppedFrames_;
    return;
  }
  if (messageCount_.load(std::memory_order_acquire) >= kMessageQueueCapacity) {
    ++droppedFrames_;
    return;
  }
  messages_[messageHead_] = parsed;
  messageHead_ = static_cast<uint8_t>((messageHead_ + 1) % kMessageQueueCapacity);
  messageCount_.fetch_add(1, std::memory_order_release);
}

void HomeAssistantClient::markWebsocketDisconnected() {
  websocketDisconnected_ = true;
}

void HomeAssistantClient::setFailure(studio::CommandStatus status) {
  for (auto& session : sessions_) {
    if (session.instanceId == studio::kInvalidInstanceId) continue;
    session.state.lastCommand = status;
    session.state.commandAttempted = true;
    session.state.stateKnown = false;
    session.state.commandPending = false;
    session.refreshNeeded = true;
    std::strcpy(session.state.stateText, "unknown");
  }
}

void HomeAssistantClient::setAuthInvalid() {
  authInvalid_ = true;
  for (auto& session : sessions_) {
    if (session.instanceId == studio::kInvalidInstanceId) continue;
    session.state.authFailed = true;
    session.state.lastCommand = studio::CommandStatus::Unavailable;
    session.state.commandAttempted = true;
    session.state.stateKnown = false;
    session.state.commandPending = false;
    session.refreshNeeded = false;
    session.refreshAfterMs = 0;
    std::strcpy(session.state.stateText, "auth_invalid");
  }
  disconnectRuntime();
  retryAt_ = 0;
}

void HomeAssistantClient::applyState(Session& session, const char* state) {
  session.refreshNeeded = false;
  session.refreshAfterMs = 0;
  session.state.present = state != nullptr;
  session.state.authFailed = false;
  if (state == nullptr) {
    session.state.available = false;
    session.state.stateKnown = false;
    std::strcpy(session.state.stateText, "missing");
    return;
  }
  session.state.available = std::strcmp(state, "unavailable") != 0 &&
                            std::strcmp(state, "unknown") != 0;
  std::strncpy(session.state.stateText, state,
               sizeof(session.state.stateText) - 1);
  session.state.stateText[sizeof(session.state.stateText) - 1] = '\0';
  const bool stateful = isStatefulDomain(session.domain);
  session.state.stateKnown = stateful && session.state.available;
  session.state.on = std::strcmp(state, "on") == 0;
  if (session.state.commandPending && session.state.stateKnown &&
      session.state.on == session.expectedOn) {
    session.state.commandPending = false;
    session.state.lastCommand = studio::CommandStatus::Succeeded;
  }
}

void HomeAssistantClient::processMessage(const ParsedWsMessage& message) {
  switch (message.type) {
    case WsMessageType::AuthRequired: {
      HA_LOG.println("ha event=ws_auth_required");
      char auth[384];
      if (buildAuth(auth, sizeof(auth), config_.token) && websocket != nullptr) {
        websocket->sendTXT(auth);
      }
      return;
    }
    case WsMessageType::AuthInvalid: {
      HA_LOG.println("ha event=ws_auth_invalid");
      setAuthInvalid();
      return;
    }
    case WsMessageType::AuthOk: {
      HA_LOG.printf("ha event=ws_auth_ok free_heap=%lu max_alloc=%lu\n",
                    static_cast<unsigned long>(ESP.getFreeHeap()),
                    static_cast<unsigned long>(ESP.getMaxAllocHeap()));
      authenticated_ = true;
      authInvalid_ = false;
      failures_ = 0;
      for (auto& session : sessions_) {
        if (session.instanceId != studio::kInvalidInstanceId) {
          session.state.authFailed = false;
        }
      }
      refreshInitialStates();
      subscriptionDirty_ = true;
      return;
    }
    case WsMessageType::Result: {
      const uint32_t id = message.id;
      const bool success = message.success;
      if (id == subscriptionId_) {
        subscribed_ = success;
        HA_LOG.printf("ha event=subscription_result success=%u\n",
                      success ? 1u : 0u);
        if (success) {
          // A subscribed WebSocket is sufficient to route service calls. Initial
          // REST reads are best-effort state confirmation and may be deferred
          // under mixed BLE/Wi-Fi memory pressure; keep that state honest as
          // unknown without holding sequence preparation in Connecting.
          for (auto& session : sessions_) {
            if (session.instanceId != studio::kInvalidInstanceId &&
                !session.state.present) {
              markStateUnknown(session.state);
            }
          }
          HA_LOG.println("ha event=protocol_ready state=unknown");
        }
        return;
      }
      for (auto& session : sessions_) {
        if (session.pendingMessageId != id) continue;
        session.pendingMessageId = 0;
        if (!success) {
          session.state.commandPending = false;
          session.state.lastCommand = studio::CommandStatus::Unavailable;
          HA_LOG.printf("ha event=service_result id=%lu success=0\n",
                        static_cast<unsigned long>(id));
        } else {
          // API acceptance completes delivery. Skip the 1 s REST reconciliation
          // for stateless domains (button/scene/script) and idempotent no-change
          // commands or states already confirmed by a WS state_changed event.
          session.state.commandPending = false;
          session.state.lastCommand = studio::CommandStatus::Succeeded;
          const bool alreadyConfirmed =
              session.state.stateKnown && session.state.on == session.expectedOn;
          if (isStatefulDomain(session.domain) && !session.commandIdempotent &&
              !alreadyConfirmed) {
            session.refreshNeeded = true;
            session.refreshAfterMs = scheduleDeadline(nowMs(), 1000);
          } else {
            session.refreshNeeded = false;
            session.refreshAfterMs = 0;
          }
          HA_LOG.printf("ha event=service_result id=%lu success=1\n",
                        static_cast<unsigned long>(id));
        }
        return;
      }
      return;
    }
    case WsMessageType::Event: {
      if (message.entityId[0] == '\0') return;
      for (auto& session : sessions_) {
        if (session.instanceId == studio::kInvalidInstanceId) continue;
        if (std::strcmp(session.entityId, message.entityId) == 0) {
          if (message.hasState) {
            applyState(session, message.state);
          } else {
            markStateUnknown(session.state);
            session.refreshNeeded = true;
            session.refreshAfterMs = 0;
          }
          return;
        }
      }
      return;
    }
    case WsMessageType::Unknown:
      return;
  }
}

void HomeAssistantClient::refreshInitialStates() {
  for (auto& session : sessions_) {
    if (session.instanceId == studio::kInvalidInstanceId) continue;
    session.refreshNeeded = true;
    session.refreshAfterMs = 0;
    session.refreshFailures = 0;
  }
}

void HomeAssistantClient::startRestRefresh(Session& session) {
  if (restInFlight_) return;
  constexpr uint32_t kMinimumRestFreeHeap = 18U * 1024U;
  constexpr uint32_t kMinimumRestLargestBlock = 6U * 1024U;
  const uint32_t freeHeap = ESP.getFreeHeap();
  const uint32_t largestBlock = ESP.getMaxAllocHeap();
  if (freeHeap < kMinimumRestFreeHeap ||
      largestBlock < kMinimumRestLargestBlock) {
    session.refreshNeeded = true;
    session.refreshAfterMs = scheduleDeadline(nowMs(), 5000);
    HA_LOG.printf("ha event=rest_deferred free_heap=%lu max_alloc=%lu\n",
                  static_cast<unsigned long>(freeHeap),
                  static_cast<unsigned long>(largestBlock));
    return;
  }

  if (restWorker_ == nullptr) {
    auto* ctx = new (std::nothrow) RestWorkerContext;
    if (ctx == nullptr) {
      session.refreshNeeded = true;
      session.refreshAfterMs = scheduleDeadline(nowMs(), 5000);
      return;
    }
    ctx->mutex = xSemaphoreCreateMutex();
    ctx->wakeSem = xSemaphoreCreateBinary();
    if (ctx->mutex == nullptr || ctx->wakeSem == nullptr) {
      destroyRestWorker(ctx);
      session.refreshNeeded = true;
      session.refreshAfterMs = scheduleDeadline(nowMs(), 5000);
      return;
    }
    restWorker_ = ctx;
  }

  RestRequest req;
  req.instanceId = session.instanceId;
  req.generation = restGeneration_;
  const size_t baseLength = std::strlen(config_.baseUrl);
  const bool trailingSlash =
      baseLength > 0 && config_.baseUrl[baseLength - 1] == '/';
  std::snprintf(req.url, sizeof(req.url), "%s%sapi/states/%s", config_.baseUrl,
                trailingSlash ? "" : "/", session.entityId);
  std::snprintf(req.auth, sizeof(req.auth), "Bearer %s", config_.token);

  xSemaphoreTake(restWorker_->mutex, portMAX_DELAY);
  if (restWorker_->requestPending || restWorker_->resultReady) {
    xSemaphoreGive(restWorker_->mutex);
    return;
  }
  restWorker_->request = req;
  restWorker_->requestPending = true;
  bool spawnNeeded = !restWorker_->taskRunning;
  if (spawnNeeded) {
    restWorker_->taskRunning = true;
  }
  xSemaphoreGive(restWorker_->mutex);

  if (spawnNeeded) {
    const BaseType_t created = xTaskCreate(
        restWorkerTask, "ha_rest", kRestWorkerStackBytes, restWorker_, 1, nullptr);
    if (created != pdPASS) {
      xSemaphoreTake(restWorker_->mutex, portMAX_DELAY);
      restWorker_->taskRunning = false;
      restWorker_->requestPending = false;
      xSemaphoreGive(restWorker_->mutex);
      session.refreshNeeded = true;
      session.refreshAfterMs = scheduleDeadline(nowMs(), 5000);
      HA_LOG.println("ha event=rest_task_oom");
      return;
    }
  }

  restConfirmingCommand_ = session.state.commandPending;
  session.refreshNeeded = false;
  session.refreshAfterMs = 0;
  restInFlight_ = true;
  restInFlightInstance_ = session.instanceId;
  xSemaphoreGive(restWorker_->wakeSem);
}

void HomeAssistantClient::pollRestResult() {
  if (restWorker_ == nullptr) return;
  RestResult result;
  bool ready = false;
  xSemaphoreTake(restWorker_->mutex, portMAX_DELAY);
  if (restWorker_->resultReady) {
    result = restWorker_->result;
    restWorker_->resultReady = false;
    ready = true;
  }
  xSemaphoreGive(restWorker_->mutex);
  if (!ready) return;

  const bool confirmingCommand = restConfirmingCommand_;
  restInFlight_ = false;
  restInFlightInstance_ = studio::kInvalidInstanceId;
  restConfirmingCommand_ = false;

  if (result.generation != restGeneration_) return;
  if (result.authError) {
    HA_LOG.printf("ha event=rest_auth_invalid status=%d\n", result.httpStatus);
    setAuthInvalid();
    return;
  }

  Session* session = sessionFor(result.instanceId);
  if (session == nullptr) return;

  bool retry = false;
  if (result.valid) {
    applyState(*session, result.state);
    session->refreshFailures = 0;
    HA_LOG.printf("ha event=rest_state entity=%s state=%s free_heap=%lu max_alloc=%lu\n",
                  session->entityId, result.state,
                  static_cast<unsigned long>(ESP.getFreeHeap()),
                  static_cast<unsigned long>(ESP.getMaxAllocHeap()));
  } else if (result.notFound) {
    applyState(*session, nullptr);
    session->refreshFailures = 0;
  } else {
    markStateUnknown(session->state);
    retry = true;
  }

  if (confirmingCommand && session->state.commandPending) {
    session->state.commandPending = false;
    session->state.lastCommand = studio::CommandStatus::Unavailable;
  }
  if (retry) {
    session->refreshNeeded = true;
    if (session->refreshFailures < 4) ++session->refreshFailures;
    const uint32_t delay = session->refreshFailures >= 4
                               ? 30000u
                               : 1000u << session->refreshFailures;
    session->refreshAfterMs = scheduleDeadline(nowMs(), delay);
    HA_LOG.printf("ha event=rest_retry status=%d free_heap=%lu max_alloc=%lu\n",
                  result.httpStatus, static_cast<unsigned long>(ESP.getFreeHeap()),
                  static_cast<unsigned long>(ESP.getMaxAllocHeap()));
  }
}

void HomeAssistantClient::rebuildSubscription() {
  if (!authenticated_) return;
  if (subscriptionId_ != 0) {
    char unsubscribe[96];
    std::snprintf(unsubscribe, sizeof(unsubscribe),
                  "{\"id\":%lu,\"type\":\"unsubscribe_events\","
                  "\"subscription\":%lu}",
                  static_cast<unsigned long>(nextMessageId_++),
                  static_cast<unsigned long>(subscriptionId_));
    if (websocket != nullptr) websocket->sendTXT(unsubscribe);
  }
  subscriptionId_ = nextMessageId_++;
  JsonDocument doc;
  doc["id"] = subscriptionId_;
  doc["type"] = "subscribe_trigger";
  JsonArray triggers = doc["trigger"].to<JsonArray>();
  for (const auto& session : sessions_) {
    if (session.instanceId == studio::kInvalidInstanceId) continue;
    JsonObject trigger = triggers.add<JsonObject>();
    trigger["platform"] = "state";
    trigger["entity_id"] = session.entityId;
  }
  char payload[512] = "";
  const size_t payloadLength = serializeJson(doc, payload, sizeof(payload));
  subscribed_ = false;
  if (websocket != nullptr && payloadLength < sizeof(payload)) {
    websocket->sendTXT(reinterpret_cast<uint8_t*>(payload), payloadLength);
  }
  subscriptionDirty_ = false;
}

void HomeAssistantClient::loop() {
  const uint32_t now = nowMs();
  if (sessionCount_ == 0) return;
  if (authInvalid_) return;
  if (!wifiStarted_) {
    if (deadlineReached(now, retryAt_)) connectRuntime();
    return;
  }
  if (WiFi.status() != WL_CONNECTED) {
    if (wifiDisconnectedAt_ == 0) wifiDisconnectedAt_ = now;
    if (now - wifiDisconnectedAt_ > 10000) {
      HA_LOG.printf("ha event=wifi_timeout status=%d free_heap=%lu max_alloc=%lu\n",
                    static_cast<int>(WiFi.status()),
                    static_cast<unsigned long>(ESP.getFreeHeap()),
                    static_cast<unsigned long>(ESP.getMaxAllocHeap()));
      // A cached channel/BSSID that no longer answers must not steer the
      // next attempt; fall back to a full scan.
      if (fastJoinAttempt_) wifi_station_cache::invalidate();
      disconnectRuntime();
      ++failures_;
      const uint32_t delay = 1000u << (failures_ > 4 ? 4 : failures_);
      retryAt_ = scheduleDeadline(now, delay);
    }
    return;
  }
  wifiDisconnectedAt_ = 0;
  if (!wifiAssociated_) {
    wifiAssociated_ = true;
    wifi_station_cache::rememberCurrent(config_.wifiSsid);
    HA_LOG.printf("ha event=wifi_connected fast=%u elapsed_ms=%lu\n",
                  fastJoinAttempt_ ? 1u : 0u,
                  static_cast<unsigned long>(now - wifiStartedAtMs_));
  }
  if (!websocketStarted_) {
    if (!deadlineReached(now, retryAt_)) return;
    char host[80];
    uint16_t port = 8123;
    if (!parseEndpoint(config_.baseUrl, host, sizeof(host), port)) {
      setFailure(studio::CommandStatus::InvalidArgument);
      return;
    }
    if (websocket == nullptr) {
      websocket = new (std::nothrow) WebSocketsClient;
      if (websocket == nullptr) {
        setFailure(studio::CommandStatus::Unavailable);
        retryAt_ = scheduleDeadline(now, 2000);
        return;
      }
    }
    activeClient = this;
    HA_LOG.printf("ha event=ws_begin free_heap=%lu max_alloc=%lu\n",
                  static_cast<unsigned long>(ESP.getFreeHeap()),
                  static_cast<unsigned long>(ESP.getMaxAllocHeap()));
    websocket->begin(host, port, "/api/websocket");
    websocket->onEvent(websocketEvent);
    websocket->setReconnectInterval(0);
    websocketStarted_ = true;
  }
  websocket->loop();
  if (websocketDisconnected_) {
    websocketDisconnected_ = false;
    websocketStarted_ = authenticated_ = subscribed_ = false;
    subscriptionId_ = 0;
    retryAt_ = scheduleDeadline(now, 1000);
    HA_LOG.printf("ha event=ws_disconnected free_heap=%lu max_alloc=%lu\n",
                  static_cast<unsigned long>(ESP.getFreeHeap()),
                  static_cast<unsigned long>(ESP.getMaxAllocHeap()));
    return;
  }
  if (droppedFrames_ > 0) {
    HA_LOG.printf("ha event=ws_frames_skipped count=%lu\n",
                  static_cast<unsigned long>(droppedFrames_));
    droppedFrames_ = 0;
  }
  while (messageCount_.load(std::memory_order_acquire) > 0) {
    // Consume the slot before handling it: an `auth_invalid` handler tears the
    // runtime down and zeroes messageCount_.
    const ParsedWsMessage message = messages_[messageTail_];
    messageTail_ = static_cast<uint8_t>((messageTail_ + 1) % kMessageQueueCapacity);
    messageCount_.fetch_sub(1, std::memory_order_release);
    processMessage(message);
    if (!websocketStarted_) return;
  }
  pollRestResult();
  if (authInvalid_ || !websocketStarted_) return;
  if (subscriptionDirty_) rebuildSubscription();
  for (auto& session : sessions_) {
    if (session.state.commandPending && now - session.pendingSince >= 5000) {
      session.refreshNeeded = true;
    }
  }
  if (!restInFlight_) {
    for (auto& session : sessions_) {
      if (authenticated_ &&
          session.instanceId != studio::kInvalidInstanceId &&
          session.refreshNeeded &&
          deadlineReached(now, session.refreshAfterMs)) {
        startRestRefresh(session);
        break;
      }
    }
  }
}

studio::CommandStatus HomeAssistantClient::dispatch(
    const studio::DeviceCommand& command) {
  Session* session = sessionFor(command.instanceId);
  if (session == nullptr || authInvalid_ || !authenticated_ || !subscribed_ ||
      !session->state.present || !session->state.available) {
    return studio::CommandStatus::Unavailable;
  }
  if (!commandSupported(session->domain, command.type)) {
    return studio::CommandStatus::Unsupported;
  }
  if (session->state.commandPending) {
    return studio::CommandStatus::Busy;
  }
  char payload[320];
  const uint32_t id = nextMessageId_++;
  if (!buildServiceCall(payload, sizeof(payload), id, session->domain,
                        command.type, session->entityId) ||
      websocket == nullptr || !websocket->sendTXT(payload)) {
    return studio::CommandStatus::QueueFull;
  }
  const bool expectedOn = command.type == studio::CommandType::TurnOn;
  session->pendingMessageId = id;
  session->state.commandPending = true;
  session->state.commandAttempted = true;
  session->state.lastCommand = studio::CommandStatus::Queued;
  session->pendingSince = nowMs();
  session->expectedOn = expectedOn;
  session->commandIdempotent =
      isStatefulDomain(session->domain) && session->state.stateKnown &&
      session->state.on == expectedOn;
  return studio::CommandStatus::Succeeded;
}

studio::DeviceRuntimeState HomeAssistantClient::runtimeState(
    studio::InstanceId instanceId) const {
  studio::DeviceRuntimeState state;
  const Session* session = sessionFor(instanceId);
  if (session == nullptr) return state;
  if (authInvalid_ || session->state.authFailed) {
    state.link = studio::LinkState::Disconnected;
    state.protocolReady = false;
    state.quality = studio::StateQuality::Unknown;
    state.commandFailed = true;
    state.pairingRejected = true;
    return state;
  }
  if (WiFi.status() != WL_CONNECTED) {
    state.link = wifiStarted_ ? studio::LinkState::Connecting
                              : studio::LinkState::Disconnected;
  } else {
    state.link = studio::LinkState::Connected;
  }
  state.protocolReady = authenticated_ && subscribed_ && session->state.present;
  state.quality = session->state.stateKnown ? studio::StateQuality::Confirmed
                                            : studio::StateQuality::Unknown;
  state.commandPending = session->state.commandPending;
  state.commandFailed = session->state.commandAttempted &&
                        !session->state.commandPending &&
                        session->state.lastCommand != studio::CommandStatus::Succeeded;
  return state;
}

const EntityState* HomeAssistantClient::entityState(
    studio::InstanceId instanceId) const {
  const Session* session = sessionFor(instanceId);
  return session != nullptr ? &session->state : nullptr;
}

}  // namespace home_assistant

#endif
