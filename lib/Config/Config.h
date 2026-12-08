#pragma once
#include <Arduino.h>
#include <IPAddress.h>

// ── Network ──────────────────────────────────────────────
extern const char* WIFI_SSID;
extern const char* WIFI_PASSWORD;
extern IPAddress LOCAL_IP;
extern IPAddress GATEWAY_IP;
extern IPAddress SUBNET_MASK;

// ── Admin login ──────────────────────────────────────────
// SHA-256 of salt+password, set in lib/Config/secrets.h (see tools/hash_password.py).
extern const char* ADMIN_SALT;
extern const char* ADMIN_HASH;

// Keep read-only pages (dashboard, ad-block stats) open on the LAN.
// Set to 1 to require the admin login for those pages too; every write
// endpoint requires the login either way.
#define REQUIRE_LOGIN_FOR_READ 0

// ── Sensor pins ──────────────────────────────────────────
#define DHT_TYPE    DHT11

#define PIR_PIN     D8       // GPIO15
#define DHT_PIN     3        // GPIO3 / RX; avoids D0 and all boot-strap pins
#define MQ5_AO_PIN  A0       // Analog output; no other sensor may use A0

#define FAN_IR_PIN  1        // GPIO1 / TX; serial logging is disabled

// Hardware SPI uses D5 (SCK), D6 (MISO), and D7 (MOSI).
// D3 / GPIO0 is the SD chip-select pin and needs an external 10k pull-up.
#define SD_CS_PIN   D3

// ── Relay pins ───────────────────────────────────────────
#define STAIR_LAMP_RELAY_PIN   D1
#define LIVING_ROOM_RELAY_PIN  D2

// Most opto-isolated relay modules are active-low: LOW energizes the relay.
#define RELAY_ON  LOW
#define RELAY_OFF HIGH

// ── Timing constants ─────────────────────────────────────
#define GAS_WARMUP_MS        10000UL
#define GAS_OFFLINE_THRESHOLD 15
#define GAS_ALERT_THRESHOLD  400
#define STAIR_AUTO_OFF_MS    20000UL
#define CLIMATE_READ_MS      5000UL
#define GAS_READ_MS          1000UL

// ── Power management ─────────────────────────────────────
// Modem sleep and the slow CPU clock are only used when nobody has the
// dashboard open and no DNS query arrived recently, so the house DNS and the
// PIR staircase keep working at full speed while they are in use.
#define IDLE_AFTER_MS        120000UL
#define IDLE_CPU_MHZ         80
#define ACTIVE_CPU_MHZ       160

// ── Self recovery ────────────────────────────────────────
#define HEAP_CHECK_MS        10000UL
#define HEAP_CRITICAL_BYTES  5000UL
#define HEAP_STRIKES         3
