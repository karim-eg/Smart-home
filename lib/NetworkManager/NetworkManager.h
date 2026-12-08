#pragma once

#include <Arduino.h>
#include <IPAddress.h>

// Wi-Fi bring-up, reconnect handling, mDNS and the idle power mode.
class NetworkManager {
public:
  void begin();
  void loop();

  bool connected() const { return _connected; }
  IPAddress ip() const;
  int8_t rssi() const;
  bool idle() const { return _idle; }
  void setIdle(bool idle);
  uint32_t reconnects() const { return _reconnects; }
  uint32_t mdnsRefreshes() const { return _mdnsRefreshes; }

private:
  bool _connected = false;
  bool _idle = false;
  IPAddress _lastIp;
  uint32_t _lastReconnectAt = 0;
  uint32_t _reconnects = 0;
  uint32_t _mdnsRefreshes = 0;

  void onConnected();
  void refreshMdns();
};
