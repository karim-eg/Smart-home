#include "WebDashboard.h"

#include <ESP8266WiFi.h>
#include <LittleFS.h>
#include <Updater.h>

#include "AdBlocker.h"
#include "Auth.h"
#include "Config.h"
#include "StorageManager.h"

namespace {
void sendConnectionClose(ESP8266WebServer& server) { server.sendHeader("Connection", "close"); }
}

WebDashboard* WebDashboard::_instance = nullptr;

void WebDashboard::begin(WSMessageCallback onCommand, StateProvider stateProvider, AdBlocker& adBlocker,
                         Auth& auth) {
  _onCommand = onCommand;
  _stateProvider = stateProvider;
  _adBlocker = &adBlocker;
  _auth = &auth;
  _instance = this;

  _server.on("/", HTTP_GET, [this]() { handleIndex(); });
  _server.on("/index.html", HTTP_GET, [this]() { handleIndex(); });
  _server.on("/style.css", HTTP_GET, [this]() { sendFile("/style.css", "text/css; charset=utf-8"); });
  _server.on("/app.js", HTTP_GET, [this]() { sendFile("/app.js", "application/javascript; charset=utf-8"); });

  _server.on("/adblock", HTTP_GET, [this]() { handleAdBlockPage(); });
  _server.on("/adblock.html", HTTP_GET, [this]() { handleAdBlockPage(); });
  _server.on("/adblock.css", HTTP_GET, [this]() { sendFile("/adblock.css", "text/css; charset=utf-8"); });
  _server.on("/adblock.js", HTTP_GET,
             [this]() { sendFile("/adblock.js", "application/javascript; charset=utf-8"); });

  _server.on("/login", HTTP_GET, [this]() { handleLoginPage(); });
  _server.on("/api/login", HTTP_POST, [this]() { handleLogin(); });
  _server.on("/api/logout", HTTP_POST, [this]() { handleLogout(); });
  _server.on("/api/health", HTTP_GET, [this]() { handleHealth(); });

  _server.on("/api/adblock/stats", HTTP_GET, [this]() { handleAdBlockStats(); });
  _server.on("/api/adblock/history", HTTP_GET, [this]() { handleAdBlockHistory(); });
  _server.on("/api/adblock/domains", HTTP_POST, [this]() { handleAddBlockedDomain(); });
  _server.on("/api/adblock/remove", HTTP_POST, [this]() { handleRemoveBlockedDomain(); });
  _server.on("/api/command", HTTP_POST, [this]() { handleCommand(); });

  _server.on("/update", HTTP_GET, [this]() { handleUpdatePage(); });
  _server.on("/update", HTTP_POST,
             [this]() {
               sendConnectionClose(_server);
               _server.send(_updateSucceeded ? 200 : 500, "text/plain; charset=utf-8",
                            _updateSucceeded ? "Update complete. The device is restarting..." : "Update failed.");
               if (_updateSucceeded) _rebootRequested = true;
             },
             [this]() { handleFirmwareUpload(); });

  _server.onNotFound([this]() {
    sendConnectionClose(_server);
    _server.send(404, "text/plain; charset=utf-8", "Not found");
  });

  _server.begin();

  _webSocket.begin();
  _webSocket.onEvent(staticWSEvent);
}

void WebDashboard::loop() {
  _server.handleClient();
  _webSocket.loop();
  sweepClients();
  if (_rebootRequested) {
    delay(250);
    ESP.restart();
  }
}

// ── helpers ──────────────────────────────────────────────

void WebDashboard::sendFile(const char* path, const char* contentType) {
  File file = LittleFS.open(path, "r");
  if (!file) {
    sendConnectionClose(_server);
    _server.send(404, "text/plain; charset=utf-8",
                 "الملف غير موجود في LittleFS. ارفع ملفات data باستخدام uploadfs.");
    return;
  }
  _server.sendHeader("Cache-Control", "no-cache");
  sendConnectionClose(_server);
  _server.streamFile(file, contentType);
  file.close();
}

void WebDashboard::redirectTo(const char* location) {
  _server.sendHeader("Location", location);
  sendConnectionClose(_server);
  _server.send(302, "text/plain; charset=utf-8", "");
}

bool WebDashboard::authorized() {
  if (!_auth || !_auth->configured()) return false;
  const String token = Auth::tokenFromCookie(_server.header("Cookie"));
  if (!token.length()) return false;
  return _auth->validSession(token);
}

// Returns false after sending the refusal, so handlers can `if (!authorized()) return deny();`
bool WebDashboard::deny() {
  if (_server.uri().startsWith("/api/")) {
    sendConnectionClose(_server);
    _server.send(401, "application/json; charset=utf-8", "{\"error\":\"login required\"}");
  } else {
    redirectTo("/login");
  }
  return false;
}

// ── pages ───────────────────────────────────────────────

void WebDashboard::handleIndex() {
#if REQUIRE_LOGIN_FOR_READ
  if (!authorized()) {
    deny();
    return;
  }
#endif
  sendFile("/index.html", "text/html; charset=utf-8");
}

void WebDashboard::handleAdBlockPage() {
#if REQUIRE_LOGIN_FOR_READ
  if (!authorized()) {
    deny();
    return;
  }
#endif
  sendFile("/adblock.html", "text/html; charset=utf-8");
}

void WebDashboard::handleUpdatePage() {
  if (!authorized()) {
    deny();
    return;
  }
  sendFile("/update.html", "text/html; charset=utf-8");
}

void WebDashboard::handleLoginPage() { sendFile("/login.html", "text/html; charset=utf-8"); }

// ── login ───────────────────────────────────────────────

void WebDashboard::handleLogin() {
  if (!_auth || !_auth->configured()) {
    sendConnectionClose(_server);
    _server.send(503, "text/html; charset=utf-8",
                 "<meta charset=\"utf-8\"><p>لم يتم ضبط كلمة مرور الأدمن. أضف ADMIN_PASSWORD_HASH في "
                 "lib/Config/secrets.h ثم ارفع الfirmware مرة أخرى.</p>");
    return;
  }
  if (_auth->lockedOut()) {
    redirectTo("/login?e=locked");
    return;
  }
  const String password = _server.arg("password");
  if (!_auth->checkPassword(password)) {
    _auth->noteFailure();
    redirectTo("/login?e=1");
    return;
  }
  _auth->noteSuccess();
  const String token = _auth->createSession();
  if (!token.length()) {
    redirectTo("/login?e=2");
    return;
  }
  _server.sendHeader("Set-Cookie", Auth::cookieHeader(token, Auth::SESSION_MAX_MS / 1000));
  redirectTo("/");
}

void WebDashboard::handleLogout() {
  const String token = Auth::tokenFromCookie(_server.header("Cookie"));
  if (_auth && token.length()) _auth->dropSession(token);
  _server.sendHeader("Set-Cookie", Auth::clearCookieHeader());
  redirectTo("/login");
}

// ── API ─────────────────────────────────────────────────

void WebDashboard::handleHealth() {
  String json;
  json.reserve(360);
  json += "{\"uptime\":";
  json += millis() / 1000UL;
  json += ",\"freeHeap\":";
  json += ESP.getFreeHeap();
  json += ",\"maxBlock\":";
  json += ESP.getMaxFreeBlockSize();
  json += ",\"fragmentation\":";
  json += ESP.getHeapFragmentation();
  json += ",\"cpuMhz\":";
  json += ESP.getCpuFreqMHz();
  json += ",\"rssi\":";
  json += WiFi.RSSI();
  json += ",\"clients\":";
  json += clientCount();
  json += ",\"sessions\":";
  json += _auth ? _auth->sessionCount() : 0;
  json += ",\"authConfigured\":";
  json += (_auth && _auth->configured()) ? "true" : "false";
  json += ",\"sd\":";
  json += storage.sdReady() ? "true" : "false";
  json += ",\"sdProbeMs\":";
  json += storage.sdProbeMs();
  json += ",\"dns\":{";
  if (_adBlocker) {
    json += "\"queries\":";
    json += _adBlocker->queries();
    json += ",\"blocked\":";
    json += _adBlocker->blocked();
    json += ",\"forwarded\":";
    json += _adBlocker->forwarded();
    json += ",\"dropped\":";
    json += _adBlocker->dropped();
  }
  json += "}}";

  _server.sendHeader("Cache-Control", "no-store");
  sendConnectionClose(_server);
  _server.send(200, "application/json; charset=utf-8", json);
}

void WebDashboard::handleAdBlockStats() {
#if REQUIRE_LOGIN_FOR_READ
  if (!authorized()) {
    deny();
    return;
  }
#endif
  _server.sendHeader("Cache-Control", "no-store");
  sendConnectionClose(_server);
  _server.send(200, "application/json; charset=utf-8", _adBlocker ? _adBlocker->statsJson() : "{}");
}

void WebDashboard::handleAdBlockHistory() {
#if REQUIRE_LOGIN_FOR_READ
  if (!authorized()) {
    deny();
    return;
  }
#endif
  _server.sendHeader("Cache-Control", "no-store");
  sendConnectionClose(_server);
  _server.send(200, "application/json; charset=utf-8", _adBlocker ? _adBlocker->historyJson() : "{\"events\":[]}");
}

void WebDashboard::handleAddBlockedDomain() {
  if (!authorized()) {
    deny();
    return;
  }
  String message;
  if (!_adBlocker || !_adBlocker->addDomain(_server.arg("domain"), message)) {
    sendConnectionClose(_server);
    _server.send(400, "text/plain; charset=utf-8", message.length() ? message : "خدمة حجب الإعلانات غير متاحة");
    return;
  }
  sendConnectionClose(_server);
  _server.send(200, "text/plain; charset=utf-8", message);
}

void WebDashboard::handleRemoveBlockedDomain() {
  if (!authorized()) {
    deny();
    return;
  }
  if (!_adBlocker || !_adBlocker->removeDomain(_server.arg("domain"))) {
    sendConnectionClose(_server);
    _server.send(404, "text/plain; charset=utf-8", "النطاق غير موجود");
    return;
  }
  sendConnectionClose(_server);
  _server.send(200, "text/plain; charset=utf-8", "تم الحذف");
}

void WebDashboard::handleCommand() {
  if (!authorized()) {
    deny();
    return;
  }
  const String command = _server.arg("cmd");
  if (!command.length()) {
    sendConnectionClose(_server);
    _server.send(400, "application/json; charset=utf-8", "{\"error\":\"Missing command\"}");
    return;
  }
  if (_onCommand) _onCommand(command);
  _server.sendHeader("Cache-Control", "no-store");
  sendConnectionClose(_server);
  _server.send(200, "application/json; charset=utf-8", _stateProvider ? _stateProvider() : "{}");
}

void WebDashboard::handleFirmwareUpload() {
  if (!authorized()) {
    _server.send(401, "text/plain; charset=utf-8", "login required");
    return;
  }

  HTTPUpload& upload = _server.upload();
  if (upload.status == UPLOAD_FILE_START) {
    _updateSucceeded = false;
    const size_t maxSketchSpace = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
    if (!Update.begin(maxSketchSpace)) _updateSucceeded = false;
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (Update.isRunning()) Update.write(upload.buf, upload.currentSize);
  } else if (upload.status == UPLOAD_FILE_END) {
    _updateSucceeded = Update.isRunning() && Update.end(true) && !Update.hasError();
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    Update.end();
  }
}

// ── websocket ───────────────────────────────────────────

uint8_t WebDashboard::clientCount() const {
  uint8_t count = 0;
  for (uint8_t i = 0; i < MAX_WS_CLIENTS; ++i) {
    if (_clients[i].active) ++count;
  }
  return count;
}

void WebDashboard::broadcastState() {
  if (!_stateProvider || clientCount() == 0) return;
  String payload = _stateProvider();
  for (uint8_t i = 0; i < MAX_WS_CLIENTS; ++i) {
    if (_clients[i].active) _webSocket.sendTXT(i, payload);
  }
}

// Browsers that went to sleep, changed Wi-Fi or closed without a close frame
// leave a socket behind. Drop anything that has been quiet for a minute.
void WebDashboard::sweepClients() {
  if (millis() - _lastSweep < WS_SWEEP_MS) return;
  _lastSweep = millis();
  for (uint8_t i = 0; i < MAX_WS_CLIENTS; ++i) {
    if (!_clients[i].active) continue;
    if (millis() - _clients[i].lastSeen < WS_IDLE_MS) continue;
    _webSocket.disconnect(i);
    _clients[i].active = false;
  }
}

void WebDashboard::staticWSEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t len) {
  if (_instance) _instance->handleWSEvent(num, type, payload, len);
}

void WebDashboard::handleWSEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t len) {
  if (num >= MAX_WS_CLIENTS) return;
  WsClient& client = _clients[num];

  switch (type) {
    case WStype_CONNECTED:
      client.active = true;
      client.lastSeen = millis();
      if (_stateProvider) {
        String payload = _stateProvider();
        _webSocket.sendTXT(num, payload);
      }
      return;

    case WStype_DISCONNECTED:
      client.active = false;
      return;

    case WStype_PING:
    case WStype_PONG:
      client.lastSeen = millis();
      return;

    case WStype_TEXT: {
      client.lastSeen = millis();
      // The socket carries only the heartbeat. Commands must go through the
      // authenticated HTTP endpoint, so nothing here can toggle a relay.
      return;
    }

    default:
      return;
  }
}
