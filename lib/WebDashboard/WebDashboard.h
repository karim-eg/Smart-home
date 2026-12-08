#pragma once

#include <Arduino.h>
#include <ESP8266WebServer.h>
#include <WebSocketsServer.h>
#include <functional>

class AdBlocker;
class Auth;

using WSMessageCallback = std::function<void(const String&)>;
using StateProvider = std::function<String()>;

// Serves the dashboard pages and the small JSON API.
//
// Every state-changing endpoint requires an admin session; read-only pages are
// open on the LAN unless REQUIRE_LOGIN_FOR_READ is set in Config.h. HTTP
// responses are sent with Connection: close so no half-open keep-alive socket
// can sit on the ESP8266's small socket pool.
class WebDashboard {
public:
  void begin(WSMessageCallback onCommand, StateProvider stateProvider, AdBlocker& adBlocker, Auth& auth);

  void loop();
  void broadcastState();
  uint8_t clientCount() const;

private:
  static constexpr uint8_t MAX_WS_CLIENTS = 8;
  static constexpr uint32_t WS_IDLE_MS = 60000;
  static constexpr uint32_t WS_SWEEP_MS = 5000;

  struct WsClient {
    bool active = false;
    uint32_t lastSeen = 0;
  };

  ESP8266WebServer _server{80};
  WebSocketsServer _webSocket{81};
  WSMessageCallback _onCommand;
  StateProvider _stateProvider;
  AdBlocker* _adBlocker = nullptr;
  Auth* _auth = nullptr;
  WsClient _clients[MAX_WS_CLIENTS];
  uint32_t _lastSweep = 0;

  bool _updateSucceeded = false;
  bool _rebootRequested = false;

  void sendFile(const char* path, const char* contentType);
  void redirectTo(const char* location);
  bool authorized();
  bool deny();

  void handleIndex();
  void handleAdBlockPage();
  void handleUpdatePage();
  void handleLoginPage();
  void handleLogin();
  void handleLogout();
  void handleHealth();
  void handleAdBlockStats();
  void handleAdBlockHistory();
  void handleAddBlockedDomain();
  void handleRemoveBlockedDomain();
  void handleCommand();
  void handleFirmwareUpload();

  void sweepClients();
  void handleWSEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t len);

  static WebDashboard* _instance;
  static void staticWSEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t len);
};
