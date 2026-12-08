#include <Arduino.h>
#include "Auth.h"
#include "StorageManager.h"
#include "Config.h"
#include "ClimateSensor.h"
#include "GasSensor.h"
#include "LivingRoomLamp.h"
#include "Staircase.h"
#include "NetworkManager.h"
#include "WebDashboard.h"
#include "AdBlocker.h"
#include "FanController.h"

// ── Modules ──────────────────────────────────────────────
ClimateSensor  climate;
GasSensor      gas;
LivingRoomLamp livingRoom;
Staircase      staircase;
NetworkManager network;
WebDashboard   dashboard;
AdBlocker      adBlocker;
FanController  fan;
Auth           auth;

// ── Timers ───────────────────────────────────────────────
unsigned long lastClimateRead = 0;
unsigned long lastGasRead     = 0;
unsigned long lastHeapCheck   = 0;
unsigned long lastPowerCheck  = 0;
uint8_t       heapStrikes     = 0;
bool          idleMode        = false;

// Builds the JSON payload sent to every connected browser.
String buildStateJson() {
  String json;
  json.reserve(240);

  json += "{\"l1\":\"";
  json += livingRoom.stateString();
  json += "\",\"l2\":\"";
  json += staircase.stateString();
  json += "\",\"mode\":\"";
  json += staircase.modeString();
  json += "\",\"temp\":\"";
  json += String(climate.temperature(), 1);
  json += "\",\"hum\":\"";
  json += String(climate.humidity(), 1);
  json += "\",\"gasStatus\":\"";
  json += String(gas.statusString());
  json += "\",\"gasAlert\":";
  json += gas.alert() ? "true" : "false";
  json += ",\"gasRaw\":";
  json += gas.analogValue();
  json += ",\"fanAutoStart\":";
  json += fan.autoStartEnabled() ? "true" : "false";
  json += "}";
  return json;
}

// Routes commands from the authenticated dashboard endpoint.
void onCommand(const String& msg) {
  if (msg == "l1_on")                 livingRoom.turnOn();
  else if (msg == "l1_off")           livingRoom.turnOff();
  else if (msg == "stair_manual_on")  staircase.setManual(true);
  else if (msg == "stair_manual_off") staircase.setOff();
  else if (msg == "stair_auto_on")    staircase.setAuto(true);
  else if (msg == "stair_auto_off")   staircase.setOff();
  else if (msg == "fan_auto_start_on")  fan.setAutoStartEnabled(true);
  else if (msg == "fan_auto_start_off") fan.setAutoStartEnabled(false);
  else if (msg == "fan_power_speed")    fan.powerAndSpeed();
  else if (msg == "fan_swing")          fan.swing();

  dashboard.broadcastState();
}

// State is only pushed while a browser is actually connected, so an idle
// house does no JSON building and no socket writes.
void publishState() {
  if (dashboard.clientCount() > 0) dashboard.broadcastState();
}

// Idle when nobody has the dashboard open and no DNS query arrived recently.
void updatePowerMode() {
  const bool busy = dashboard.clientCount() > 0 || adBlocker.lastQueryAgeMs() < IDLE_AFTER_MS;
  if (busy == idleMode) {
    network.setIdle(!busy);
    idleMode = !busy;
  }
}

// Last resort: if the heap stays critically low the web server is about to
// stop answering. Reboot ourselves instead of waiting for a physical reset.
void checkHeap() {
  if (millis() < 60000UL) return;  // let the boot settle first
  if (ESP.getFreeHeap() < HEAP_CRITICAL_BYTES) {
    if (++heapStrikes >= HEAP_STRIKES) ESP.restart();
  } else {
    heapStrikes = 0;
  }
}

void setup() {
  // Establish a defined relay-off level before other startup work begins.
  pinMode(STAIR_LAMP_RELAY_PIN, OUTPUT);
  pinMode(LIVING_ROOM_RELAY_PIN, OUTPUT);
  digitalWrite(STAIR_LAMP_RELAY_PIN, RELAY_OFF);
  digitalWrite(LIVING_ROOM_RELAY_PIN, RELAY_OFF);

  storage.begin();

  climate.begin();
  gas.begin();
  livingRoom.begin();
  staircase.begin();
  network.begin();
  adBlocker.begin();
  fan.begin();
  auth.begin();
  dashboard.begin(onCommand, buildStateJson, adBlocker, auth);
}

void loop() {
  network.loop();
  adBlocker.loop();
  dashboard.loop();

  if (staircase.loop()) publishState();

  if (millis() - lastClimateRead > CLIMATE_READ_MS) {
    lastClimateRead = millis();
    if (climate.update()) publishState();
  }

  if (millis() - lastGasRead > GAS_READ_MS) {
    lastGasRead = millis();
    if (gas.update()) publishState();
  }

  if (millis() - lastPowerCheck > 5000UL) {
    lastPowerCheck = millis();
    updatePowerMode();
  }

  if (millis() - lastHeapCheck > HEAP_CHECK_MS) {
    lastHeapCheck = millis();
    checkHeap();
  }

  delay(10);
}
