#include "core/wifi_arbiter.h"

#if !defined(UI_SIMULATOR) && !defined(WIFI_CONFIGURATION_NATIVE)

#include <Arduino.h>
#include <WiFi.h>
#include <esp_netif.h>

namespace studio {

bool WifiArbiter::applyEffectiveMode() {
  // Globally disable Wi-Fi NVS persistence and automatic reconnects before
  // touching the radio so mode/begin/softAP calls never stall SPI flash with
  // nvs.net80211 writes or trigger surprise reconnect storms during BLE shoots.
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  const WifiModeRequest mode = state_.effectiveMode();
  const wifi_mode_t target =
      mode == WifiModeRequest::ApStation ? WIFI_AP_STA : WIFI_STA;
  if (!WiFi.mode(target)) return false;
  // Enforce STA modem sleep per ADR-025 for BLE/Wi-Fi coexistence. Keep AP
  // awake while Portal serves SoftAP clients.
  WiFi.setSleep(mode == WifiModeRequest::Station);
  return true;
}

bool WifiArbiter::acquire(WifiOwner owner, WifiModeRequest mode) {
  const bool wasOwned = state_.hasOwner(owner);
  const WifiModeRequest previousEffective = state_.effectiveMode();
  const bool wasShuttingDown = state_.shutdownPending();
  state_.acquire(owner, mode);
  if (!applyEffectiveMode()) {
    if (!wasOwned) {
      // Roll back the failed acquisition cleanly without leaving a ghost lease.
      const uint32_t now = millis();
      const WifiArbiterState::Action action = state_.release(owner, now);
      if (action == WifiArbiterState::Action::BeginTeardown && !wasShuttingDown) {
        WiFi.mode(WIFI_OFF);
        state_.forceClearedForRestart();
      }
    } else if (previousEffective != state_.effectiveMode()) {
      state_.setMode(owner, previousEffective);
    }
    return false;
  }
  return true;
}

bool WifiArbiter::setMode(WifiOwner owner, WifiModeRequest mode) {
  if (!state_.hasOwner(owner)) return false;
  const WifiModeRequest previousEffective = state_.effectiveMode();
  if (!state_.setMode(owner, mode)) return false;
  if (previousEffective == WifiModeRequest::ApStation &&
      state_.effectiveMode() == WifiModeRequest::Station) {
    WiFi.softAPdisconnect(false);
  }
  return applyEffectiveMode();
}

void WifiArbiter::release(WifiOwner owner) {
  const WifiModeRequest previousEffective = state_.effectiveMode();
  const WifiArbiterState::Action action = state_.release(owner, millis());
  if (action == WifiArbiterState::Action::BeginTeardown) {
    // Two-phase teardown: never call WiFi.disconnect(true, false), which can
    // deinitialize the ESP32-C3 Wi-Fi driver before the tcpip task sends its
    // DHCP release. Stop DHCP client, disconnect without turning off Wi-Fi,
    // and power off the radio in loop() after the 250 ms settle window.
    esp_netif_t* station = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (station != nullptr) esp_netif_dhcpc_stop(station);
    WiFi.disconnect(false, false);
    WiFi.softAPdisconnect(false);
    return;
  }
  if (state_.hasAnyOwner() &&
      previousEffective == WifiModeRequest::ApStation &&
      state_.effectiveMode() == WifiModeRequest::Station) {
    WiFi.softAPdisconnect(false);
    applyEffectiveMode();
  }
}

void WifiArbiter::loop(uint32_t nowMs) {
  if (!state_.shutdownPending()) return;
  const bool connected = WiFi.status() == WL_CONNECTED;
  if (state_.tick(nowMs, connected) == WifiArbiterState::Action::PowerOffRadio) {
    WiFi.mode(WIFI_OFF);
  }
}

void WifiArbiter::prepareForRestart() { state_.forceClearedForRestart(); }

bool WifiArbiter::radioOff() const {
  return !state_.hasAnyOwner() && !state_.shutdownPending() &&
         WiFi.getMode() == WIFI_OFF;
}

WifiArbiter& wifiArbiter() {
  static WifiArbiter instance;
  return instance;
}

}  // namespace studio

#endif
