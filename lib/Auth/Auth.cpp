#include "Auth.h"

#include <string.h>

#include "Config.h"
#include "Sha256.h"

const char* Auth::COOKIE_NAME = "sm_admin";

namespace {

void hexEncode(const uint8_t* in, size_t length, char* out) {
  static const char* digits = "0123456789abcdef";
  for (size_t i = 0; i < length; ++i) {
    out[i * 2] = digits[in[i] >> 4];
    out[i * 2 + 1] = digits[in[i] & 0x0f];
  }
  out[length * 2] = '\0';
}

String randomToken() {
  uint8_t raw[16];
  for (uint8_t i = 0; i < sizeof(raw); i += 4) {
    const uint32_t value = os_random();
    raw[i] = static_cast<uint8_t>(value);
    raw[i + 1] = static_cast<uint8_t>(value >> 8);
    raw[i + 2] = static_cast<uint8_t>(value >> 16);
    raw[i + 3] = static_cast<uint8_t>(value >> 24);
  }
  char hex[33];
  hexEncode(raw, sizeof(raw), hex);
  return String(hex);
}

bool sameToken(const char* a, const String& b) {
  if (b.length() != 32) return false;
  uint8_t diff = 0;
  for (uint8_t i = 0; i < 32; ++i) diff |= static_cast<uint8_t>(a[i] ^ b[i]);
  return diff == 0;
}

}  // namespace

void Auth::begin() {
  for (uint8_t i = 0; i < MAX_SESSIONS; ++i) {
    _sessions[i].active = false;
    _sessions[i].token[0] = '\0';
  }
  _failures = 0;
  _lockedUntil = 0;
}

bool Auth::configured() const {
  return ADMIN_HASH != nullptr && strlen(ADMIN_HASH) == 64 && ADMIN_SALT != nullptr;
}

bool Auth::lockedOut() {
  if (!_lockedUntil) return false;
  if (static_cast<int32_t>(millis() - _lockedUntil) >= 0) {
    _lockedUntil = 0;
    _failures = 0;
    return false;
  }
  return true;
}

bool Auth::checkPassword(const String& password) {
  if (!configured() || password.length() == 0 || password.length() > 128) return false;

  const String salted = String(ADMIN_SALT) + password;
  uint8_t digest[32];
  sha256(reinterpret_cast<const uint8_t*>(salted.c_str()), salted.length(), digest);

  char hex[65];
  hexEncode(digest, sizeof(digest), hex);

  uint8_t diff = 0;
  for (uint8_t i = 0; i < 64; ++i) {
    char a = hex[i];
    char b = ADMIN_HASH[i];
    if (a >= 'A' && a <= 'F') a = static_cast<char>(a + 32);
    if (b >= 'A' && b <= 'F') b = static_cast<char>(b + 32);
    diff |= static_cast<uint8_t>(a ^ b);
  }
  return diff == 0;
}

void Auth::noteFailure() {
  if (_failures < 255) ++_failures;
  if (_failures >= MAX_FAILURES) {
    _lockedUntil = millis() + LOCKOUT_MS;
    _failures = 0;
  }
}

void Auth::noteSuccess() {
  _failures = 0;
  _lockedUntil = 0;
}

void Auth::prune() {
  const uint32_t now = millis();
  for (uint8_t i = 0; i < MAX_SESSIONS; ++i) {
    Session& session = _sessions[i];
    if (!session.active) continue;
    if (now - session.startedAt > SESSION_MAX_MS || now - session.lastSeen > SESSION_IDLE_MS) {
      session.active = false;
      session.token[0] = '\0';
    }
  }
}

String Auth::createSession() {
  prune();
  int8_t slot = -1;
  for (uint8_t i = 0; i < MAX_SESSIONS; ++i) {
    if (!_sessions[i].active) {
      slot = static_cast<int8_t>(i);
      break;
    }
  }
  if (slot < 0) {
    // Reuse the least recently used slot instead of failing outright.
    uint8_t oldest = 0;
    for (uint8_t i = 1; i < MAX_SESSIONS; ++i) {
      if (_sessions[i].lastSeen < _sessions[oldest].lastSeen) oldest = i;
    }
    slot = static_cast<int8_t>(oldest);
  }

  const String token = randomToken();
  Session& session = _sessions[slot];
  session.active = true;
  memcpy(session.token, token.c_str(), 32);
  session.token[32] = '\0';
  session.startedAt = millis();
  session.lastSeen = millis();
  return token;
}

bool Auth::validSession(const String& token) {
  if (token.length() != 32) return false;
  prune();
  for (uint8_t i = 0; i < MAX_SESSIONS; ++i) {
    Session& session = _sessions[i];
    if (!session.active || !sameToken(session.token, token)) continue;
    session.lastSeen = millis();
    return true;
  }
  return false;
}

void Auth::dropSession(const String& token) {
  for (uint8_t i = 0; i < MAX_SESSIONS; ++i) {
    if (_sessions[i].active && sameToken(_sessions[i].token, token)) {
      _sessions[i].active = false;
      _sessions[i].token[0] = '\0';
    }
  }
}

uint8_t Auth::sessionCount() const {
  uint8_t count = 0;
  for (uint8_t i = 0; i < MAX_SESSIONS; ++i) {
    if (_sessions[i].active) ++count;
  }
  return count;
}

String Auth::cookieHeader(const String& token, uint32_t maxAgeSeconds) {
  String header = String(COOKIE_NAME) + "=" + token + "; Path=/; HttpOnly; SameSite=Lax; Max-Age=" +
                  String(maxAgeSeconds);
  return header;
}

String Auth::clearCookieHeader() { return String(COOKIE_NAME) + "=; Path=/; HttpOnly; SameSite=Lax; Max-Age=0"; }

String Auth::tokenFromCookie(const String& cookieHeader) {
  if (cookieHeader.length() == 0) return String();
  const String name = String(COOKIE_NAME) + "=";
  int index = cookieHeader.indexOf(name);
  if (index < 0) return String();
  index += name.length();
  int end = cookieHeader.indexOf(';', index);
  if (end < 0) end = cookieHeader.length();
  return cookieHeader.substring(index, end);
}
