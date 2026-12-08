#pragma once

#include <Arduino.h>

// Admin password check plus a fixed-size session store.
//
// Sessions live in RAM only, so a reboot logs everyone out. That keeps the
// store bounded: no heap growth, nothing to persist, nothing to corrupt.
class Auth {
public:
  static constexpr uint8_t MAX_SESSIONS = 4;
  static constexpr uint32_t SESSION_IDLE_MS = 30UL * 60UL * 1000UL;   // 30 min idle
  static constexpr uint32_t SESSION_MAX_MS = 12UL * 60UL * 60UL * 1000UL;  // 12 h absolute
  static constexpr uint32_t LOCKOUT_MS = 60UL * 1000UL;               // pause after failures
  static constexpr uint8_t MAX_FAILURES = 5;

  static const char* COOKIE_NAME;

  // Clears the session store. Sessions never survive a reboot.
  void begin();

  // A password hash is configured (see lib/Config/secrets.example.h).
  bool configured() const;

  // True while the login is temporarily refused after repeated failures.
  bool lockedOut();

  bool checkPassword(const String& password);
  void noteFailure();
  void noteSuccess();

  // Returns the new token, or an empty string when every session slot is taken.
  String createSession();
  bool validSession(const String& token);
  void dropSession(const String& token);
  uint8_t sessionCount() const;

  static String cookieHeader(const String& token, uint32_t maxAgeSeconds);
  static String clearCookieHeader();
  static String tokenFromCookie(const String& cookieHeader);

private:
  struct Session {
    bool active = false;
    char token[33] = {0};
    uint32_t startedAt = 0;
    uint32_t lastSeen = 0;
  };

  Session _sessions[MAX_SESSIONS];
  uint8_t _failures = 0;
  uint32_t _lockedUntil = 0;

  void prune();
};
