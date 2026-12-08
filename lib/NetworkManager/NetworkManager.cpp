#include "NetworkManager.h"
#include "Config.h"
#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>

namespace {
constexpr uint32_t BOOT_WAIT_MS = 20000;      // do not hang forever at boot
constexpr uint32_t RECONNECT_EVERY_MS = 15000;
constexpr char HOSTNAME[] = "smart-home";
}

void NetworkManager::begin() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.config(LOCAL_IP, GATEWAY_IP, SUBNET_MASK);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  const uint32_t startedAt = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startedAt < BOOT_WAIT_MS) {
    delay(50);
  }

  _connected = WiFi.status() == WL_CONNECTED;
  _lastReconnectAt = millis();
  if (_connected) onConnected();
}

void NetworkManager::loop() {
  const bool up = WiFi.status() == WL_CONNECTED;

  if (up && !_connected) {
    ++_reconnects;
    onConnected();
  } else if (!up && _connected) {
    _connected = false;
  }

  if (!up) {
    // The core's auto-reconnect is not always enough after a router reboot.
    if (millis() - _lastReconnectAt >= RECONNECT_EVERY_MS) {
      _lastReconnectAt = millis();
      WiFi.reconnect();
    }
    return;
  }

  // A new address means the old mDNS announcement is worthless.
  const IPAddress current = WiFi.localIP();
  if (current != _lastIp) {
    _lastIp = current;
    refreshMdns();
  }

  MDNS.update();
}

void NetworkManager::onConnected() {
  _connected = true;
  _lastIp = WiFi.localIP();
  configTime(0, 0, "pool.ntp.org", "time.cloudflare.com");
  refreshMdns();
}

// Re-registers the mDNS responder. Without this the smart-home.local name can
// stop resolving after a reconnect even though the device answers on its IP.
void NetworkManager::refreshMdns() {
  MDNS.end();
  if (MDNS.begin(HOSTNAME)) {
    MDNS.notifyAPChange();
    ++_mdnsRefreshes;
  }
}

IPAddress NetworkManager::ip() const { return WiFi.localIP(); }

int8_t NetworkManager::rssi() const { return WiFi.RSSI(); }

// Idle means "nobody is using the site and DNS has been quiet": drop to the
// slow clock and let the radio sleep between beacons. Full speed comes back
// the moment a client connects or a query arrives.
void NetworkManager::setIdle(bool idle) {
  if (idle == _idle) return;
  _idle = idle;
  if (idle) {
    WiFi.setSleepMode(WIFI_MODEM_SLEEP);
    system_update_cpu_freq(IDLE_CPU_MHZ);
  } else {
    WiFi.setSleepMode(WIFI_NONE_SLEEP);
    system_update_cpu_freq(ACTIVE_CPU_MHZ);
  }
}
