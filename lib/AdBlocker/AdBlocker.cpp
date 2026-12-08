#include "AdBlocker.h"

#include <ESP8266WiFi.h>
#include <SD.h>
#include <time.h>
#include "Config.h"
#include "StorageManager.h"

namespace {
const IPAddress UPSTREAM_DNS(1, 1, 1, 1);
constexpr uint16_t DNS_PORT = 53;
constexpr uint16_t UPSTREAM_LOCAL_PORT = 53000;
constexpr uint16_t PACKET_SIZE = 512;
constexpr char BLOCKLIST_PATH[] = "/block.txt";
constexpr char HISTORY_PATH[] = "/dns_history.csv";

bool validDomain(const String& value) {
  if (value.length() < 3 || value.length() > 100 || value.indexOf('.') < 1) return false;
  bool previousDot = true;
  for (size_t i = 0; i < value.length(); ++i) {
    const char c = value[i];
    if (c == '.') {
      if (previousDot || i == value.length() - 1) return false;
      previousDot = true;
    } else if (isalnum(static_cast<unsigned char>(c)) || c == '-') {
      if (previousDot && c == '-') return false;
      previousDot = false;
    } else {
      return false;
    }
  }
  return true;
}

// Reads the QNAME into a fixed buffer. No String is allocated per lookup:
// this runs for every DNS query in the house.
bool readQuestion(const uint8_t* packet, uint16_t length, char* host, size_t hostSize,
                  uint16_t& questionEnd, uint16_t& queryType) {
  if (length < 17 || packet[4] != 0 || packet[5] == 0 || hostSize < 2) return false;

  uint16_t cursor = 12;
  size_t out = 0;
  host[0] = '\0';

  while (cursor < length) {
    const uint8_t labelLength = packet[cursor++];
    if (labelLength == 0) break;
    if ((labelLength & 0xc0) || labelLength > 63 || cursor + labelLength > length) return false;
    if (out && out + 1 < hostSize) host[out++] = '.';
    for (uint8_t i = 0; i < labelLength; ++i) {
      char c = static_cast<char>(tolower(packet[cursor++]));
      if (!(isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '.')) c = '?';
      if (out + 1 < hostSize) host[out++] = c;
    }
  }

  if (cursor + 4 > length || out == 0) return false;
  host[out] = '\0';
  queryType = static_cast<uint16_t>((packet[cursor] << 8) | packet[cursor + 1]);
  questionEnd = cursor + 4;
  return true;
}

// Copies the question back with a response header and no answer records.
void sendRcode(WiFiUDP& udp, uint8_t* packet, uint16_t questionEnd, IPAddress client, uint16_t clientPort,
               uint8_t rcode) {
  packet[2] = 0x81;
  packet[3] = static_cast<uint8_t>(0x80 | (rcode & 0x0f));
  packet[6] = packet[7] = packet[8] = packet[9] = packet[10] = packet[11] = 0;
  udp.beginPacket(client, clientPort);
  udp.write(packet, questionEnd);
  udp.endPacket();
}

}  // namespace

void AdBlocker::begin() {
  _historyOnCard = storage.sdReady();
  loadDomains();

  _udp.begin(DNS_PORT);
  _upstreamUdp.begin(UPSTREAM_LOCAL_PORT);
  _lastFlushAt = millis();
  _lastQueryAt = millis();
}

void AdBlocker::loop() {
  handleUpstreamResponses();
  handleQuery();
  if (_historyOnCard && _historyUnflushed && millis() - _lastFlushAt >= FLUSH_INTERVAL_MS) flushHistory();
}

uint32_t AdBlocker::lastQueryAgeMs() const { return millis() - _lastQueryAt; }

void AdBlocker::loadDomains() {
  fs::FS& fs = storage.persistFs();
  File file = fs.open(BLOCKLIST_PATH, "r");
  if (file) {
    while (file.available() && _domainCount < MAX_DOMAINS) {
      String domain = file.readStringUntil('\n');
      domain.trim();
      domain.toLowerCase();
      if (validDomain(domain)) _domains[_domainCount++] = domain;
    }
    file.close();
  }

  if (!_domainCount) {
    static const char* defaults[] = {
        "doubleclick.net", "googlesyndication.com", "googleadservices.com",
        "adservice.google.com", "adnxs.com", "ads.yahoo.com", "adform.net",
        "taboola.com", "outbrain.com", "scorecardresearch.com"};
    for (const char* domain : defaults) {
      if (_domainCount < MAX_DOMAINS) _domains[_domainCount++] = String(domain);
    }
    saveDomains();
  }
}

bool AdBlocker::saveDomains() {
  fs::FS& fs = storage.persistFs();
  File file = fs.open(BLOCKLIST_PATH, "w");
  if (!file) return false;
  for (uint8_t i = 0; i < _domainCount; ++i) file.println(_domains[i]);
  file.flush();
  const bool saved = !file.getWriteError();
  file.close();
  return saved;
}

void AdBlocker::recordHistory(const char* host) {
  HistoryEntry& entry = _history[_historyNext];
  const time_t now = time(nullptr);
  entry.epoch = now > 1700000000 ? static_cast<uint32_t>(now) : 0;
  entry.uptime = millis() / 1000UL;
  strncpy(entry.domain, host, sizeof(entry.domain) - 1);
  entry.domain[sizeof(entry.domain) - 1] = '\0';

  _historyNext = (_historyNext + 1) % HISTORY_ITEMS;
  if (_historyCount < HISTORY_ITEMS) ++_historyCount;
  if (_historyUnflushed < HISTORY_ITEMS) ++_historyUnflushed;
}

// Writes the entries that are not on the card yet. Runs at most once a minute
// and only when a card is mounted, so a slow or missing card never blocks a
// DNS answer.
void AdBlocker::flushHistory() {
  if (!_historyOnCard) {
    _historyUnflushed = 0;
    return;
  }

  File file = SD.open(HISTORY_PATH, FILE_WRITE);
  if (!file) {
    _historyUnflushed = 0;
    return;
  }

  const uint8_t count = _historyUnflushed > _historyCount ? _historyCount : _historyUnflushed;
  for (uint8_t i = count; i > 0; --i) {
    const uint8_t index = (_historyNext + HISTORY_ITEMS - i) % HISTORY_ITEMS;
    const HistoryEntry& entry = _history[index];
    file.printf("%lu,%lu,%s\n", static_cast<unsigned long>(entry.epoch),
                static_cast<unsigned long>(entry.uptime), entry.domain);
  }
  file.flush();
  file.close();

  _historyUnflushed = 0;
  _lastFlushAt = millis();
}

String AdBlocker::historyJson() {
  String json;
  json.reserve(64 + _historyCount * 64);
  json += "{\"events\":[";
  const uint8_t start = _historyCount == HISTORY_ITEMS ? _historyNext : 0;
  for (uint8_t i = 0; i < _historyCount; ++i) {
    const HistoryEntry& entry = _history[(start + i) % HISTORY_ITEMS];
    if (i) json += ',';
    json += "{\"epoch\":";
    json += entry.epoch;
    json += ",\"uptime\":";
    json += entry.uptime;
    json += ",\"domain\":\"";
    json += entry.domain;
    json += "\"}";
  }
  json += "]}";
  return json;
}

bool AdBlocker::isBlocked(const char* host) const {
  const size_t hostLength = strlen(host);
  for (uint8_t i = 0; i < _domainCount; ++i) {
    const String& domain = _domains[i];
    if (!domain.length()) continue;
    if (hostLength == domain.length() && strcmp(host, domain.c_str()) == 0) return true;
    if (hostLength > domain.length() && strcmp(host + hostLength - domain.length(), domain.c_str()) == 0 &&
        host[hostLength - domain.length() - 1] == '.') {
      return true;
    }
  }
  return false;
}

bool AdBlocker::addDomain(const String& rawDomain, String& message) {
  String domain = rawDomain;
  domain.trim();
  domain.toLowerCase();

  if (!validDomain(domain)) {
    message = "اكتب نطاقًا صالحًا مثل ads.example.com";
    return false;
  }
  for (uint8_t i = 0; i < _domainCount; ++i) {
    if (_domains[i] == domain) {
      message = "النطاق موجود بالفعل";
      return false;
    }
  }
  if (_domainCount >= MAX_DOMAINS) {
    message = "القائمة ممتلئة (80 نطاقًا)";
    return false;
  }

  _domains[_domainCount++] = domain;
  message = saveDomains() ? "تمت الإضافة" : "تمت الإضافة في الذاكرة، وتعذر حفظها على التخزين";
  return true;
}

bool AdBlocker::removeDomain(const String& rawDomain) {
  String domain = rawDomain;
  domain.trim();
  domain.toLowerCase();

  for (uint8_t i = 0; i < _domainCount; ++i) {
    if (_domains[i] != domain) continue;
    for (uint8_t j = i + 1; j < _domainCount; ++j) _domains[j - 1] = _domains[j];
    _domains[--_domainCount] = String();
    saveDomains();
    return true;
  }
  return false;
}

String AdBlocker::statsJson() {
  String json;
  json.reserve(192 + _domainCount * 24);
  json += "{\"queries\":";
  json += _queries;
  json += ",\"blocked\":";
  json += _blocked;
  json += ",\"forwarded\":";
  json += _forwarded;
  json += ",\"dropped\":";
  json += _dropped;
  json += ",\"last\":\"";
  json += _lastDomain;
  json += "\",\"storage\":";
  json += storage.sdReady() ? "true" : "false";
  json += ",\"domains\":[";
  for (uint8_t i = 0; i < _domainCount; ++i) {
    if (i) json += ',';
    json += '"';
    json += _domains[i];
    json += '"';
  }
  json += "]}";
  return json;
}

void AdBlocker::handleQuery() {
  const int packetSize = _udp.parsePacket();
  if (packetSize < 12 || packetSize > PACKET_SIZE) return;

  uint8_t packet[PACKET_SIZE];
  const int length = _udp.read(packet, sizeof(packet));
  if (length < 12) return;

  const IPAddress client = _udp.remoteIP();
  const uint16_t clientPort = _udp.remotePort();

  ++_queries;
  _lastQueryAt = millis();

  char host[HOST_MAX];
  uint16_t questionEnd = 0;
  uint16_t queryType = 0;
  if (!readQuestion(packet, static_cast<uint16_t>(length), host, sizeof(host), questionEnd, queryType)) return;

  if (strcmp(host, _lastDomain) != 0) {
    strncpy(_lastDomain, host, sizeof(_lastDomain) - 1);
    _lastDomain[sizeof(_lastDomain) - 1] = '\0';
  }

  if (strcmp(host, "smart-home.local") == 0 && queryType == 1) {
    answerAddress(packet, static_cast<uint16_t>(length), questionEnd, client, clientPort, LOCAL_IP);
    return;
  }

  if (isBlocked(host) && (queryType == 1 || queryType == 28)) {
    ++_blocked;
    recordHistory(host);
    if (queryType == 1) answerAddress(packet, static_cast<uint16_t>(length), questionEnd, client, clientPort, IPAddress(0, 0, 0, 0));
    else sendRcode(_udp, packet, questionEnd, client, clientPort, 0);
    return;
  }

  PendingQuery* slot = nullptr;
  for (uint8_t i = 0; i < MAX_PENDING; ++i) {
    if (_pending[i].active && millis() - _pending[i].startedAt >= QUERY_TIMEOUT_MS) _pending[i].active = false;
    if (!_pending[i].active && !slot) slot = &_pending[i];
  }

  if (!slot) {
    // Answer immediately instead of dropping the query, so the client does not
    // sit waiting for a reply that will never come.
    ++_dropped;
    sendRcode(_udp, packet, questionEnd, client, clientPort, 2);  // SERVFAIL
    return;
  }

  const uint16_t clientId = static_cast<uint16_t>((packet[0] << 8) | packet[1]);
  uint16_t upstreamId = ++_nextRequestId;
  if (!upstreamId) upstreamId = ++_nextRequestId;
  packet[0] = static_cast<uint8_t>(upstreamId >> 8);
  packet[1] = static_cast<uint8_t>(upstreamId & 0xff);

  _upstreamUdp.beginPacket(UPSTREAM_DNS, DNS_PORT);
  _upstreamUdp.write(packet, length);
  if (!_upstreamUdp.endPacket()) {
    ++_dropped;
    sendRcode(_udp, packet, questionEnd, client, clientPort, 2);
    return;
  }

  slot->active = true;
  slot->upstreamId = upstreamId;
  slot->clientId = clientId;
  slot->client = client;
  slot->clientPort = clientPort;
  slot->startedAt = millis();
  ++_forwarded;
}

void AdBlocker::handleUpstreamResponses() {
  for (uint8_t i = 0; i < MAX_PENDING; ++i) {
    if (_pending[i].active && millis() - _pending[i].startedAt >= QUERY_TIMEOUT_MS) _pending[i].active = false;
  }

  const int packetSize = _upstreamUdp.parsePacket();
  if (packetSize < 12 || packetSize > PACKET_SIZE) return;

  uint8_t packet[PACKET_SIZE];
  const int length = _upstreamUdp.read(packet, sizeof(packet));
  if (length < 12) return;

  const uint16_t responseId = static_cast<uint16_t>((packet[0] << 8) | packet[1]);
  for (uint8_t i = 0; i < MAX_PENDING; ++i) {
    PendingQuery& pending = _pending[i];
    if (!pending.active || pending.upstreamId != responseId) continue;
    packet[0] = static_cast<uint8_t>(pending.clientId >> 8);
    packet[1] = static_cast<uint8_t>(pending.clientId & 0xff);
    _udp.beginPacket(pending.client, pending.clientPort);
    _udp.write(packet, length);
    _udp.endPacket();
    pending.active = false;
    return;
  }
}

void AdBlocker::answerAddress(uint8_t* packet, uint16_t length, uint16_t questionEnd, IPAddress client,
                              uint16_t clientPort, IPAddress address) {
  if (questionEnd + 16 > PACKET_SIZE) return;
  packet[2] = 0x81;
  packet[3] = 0x80;
  packet[6] = 0;
  packet[7] = 1;
  packet[8] = packet[9] = packet[10] = packet[11] = 0;

  uint16_t cursor = questionEnd;
  packet[cursor++] = 0xc0;
  packet[cursor++] = 0x0c;
  packet[cursor++] = 0;
  packet[cursor++] = 1;
  packet[cursor++] = 0;
  packet[cursor++] = 1;
  packet[cursor++] = 0;
  packet[cursor++] = 0;
  packet[cursor++] = 0;
  packet[cursor++] = 30;
  packet[cursor++] = 0;
  packet[cursor++] = 4;
  packet[cursor++] = address[0];
  packet[cursor++] = address[1];
  packet[cursor++] = address[2];
  packet[cursor++] = address[3];

  _udp.beginPacket(client, clientPort);
  _udp.write(packet, cursor);
  _udp.endPacket();
}
