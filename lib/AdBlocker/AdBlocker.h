#pragma once

#include <Arduino.h>
#include <WiFiUdp.h>

// DNS ad blocking, the blocklist, and the stats/history the dashboard shows.
//
// Everything the dashboard reads lives in RAM. The SD card is only used to
// keep the blocked-domain log across reboots, and only when one is mounted;
// the blocklist itself is saved to the SD card or, without a card, to
// LittleFS. Nothing here touches storage per DNS query.
class AdBlocker {
public:
  void begin();
  void loop();

  String statsJson();
  String historyJson();
  bool addDomain(const String& domain, String& message);
  bool removeDomain(const String& domain);

  uint32_t queries() const { return _queries; }
  uint32_t blocked() const { return _blocked; }
  uint32_t forwarded() const { return _forwarded; }
  uint32_t dropped() const { return _dropped; }
  uint32_t lastQueryAgeMs() const;
  bool historyOnCard() const { return _historyOnCard; }

private:
  static constexpr uint8_t MAX_DOMAINS = 80;
  static constexpr uint8_t MAX_PENDING = 6;
  static constexpr uint8_t HISTORY_ITEMS = 30;
  static constexpr uint8_t HOST_MAX = 96;
  static constexpr uint8_t DOMAIN_MAX = 64;
  static constexpr uint32_t QUERY_TIMEOUT_MS = 5000;
  static constexpr uint32_t FLUSH_INTERVAL_MS = 60000;

  struct HistoryEntry {
    uint32_t epoch;
    uint32_t uptime;
    char domain[DOMAIN_MAX];
  };

  struct PendingQuery {
    bool active = false;
    uint16_t upstreamId = 0;
    uint16_t clientId = 0;
    IPAddress client;
    uint16_t clientPort = 0;
    uint32_t startedAt = 0;
  };

  WiFiUDP _udp;
  WiFiUDP _upstreamUdp;

  String _domains[MAX_DOMAINS];
  uint8_t _domainCount = 0;

  uint32_t _queries = 0;
  uint32_t _blocked = 0;
  uint32_t _forwarded = 0;
  uint32_t _dropped = 0;
  uint32_t _lastQueryAt = 0;
  char _lastDomain[HOST_MAX] = "-";

  HistoryEntry _history[HISTORY_ITEMS];
  uint8_t _historyNext = 0;
  uint8_t _historyCount = 0;
  uint8_t _historyUnflushed = 0;
  bool _historyOnCard = false;
  uint32_t _lastFlushAt = 0;

  PendingQuery _pending[MAX_PENDING];
  uint16_t _nextRequestId = 0;

  void loadDomains();
  bool saveDomains();
  void recordHistory(const char* host);
  void flushHistory();
  bool isBlocked(const char* host) const;
  void handleQuery();
  void handleUpstreamResponses();
  void answerAddress(uint8_t* packet, uint16_t length, uint16_t questionEnd, IPAddress client,
                     uint16_t clientPort, IPAddress address);
};
