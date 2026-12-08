#include "StorageManager.h"

#include <LittleFS.h>
#include <SD.h>
#include "Config.h"

StorageManager storage;

// SDFS is the filesystem object behind the SD wrapper class, so it can be
// handed out as a plain fs::FS alongside LittleFS.
fs::FS& StorageManager::persistFs() {
  if (_sdReady) return SDFS;
  return LittleFS;
}

void StorageManager::begin() {
  // GPIO0 is a boot strap pin; keep the SD card deselected during boot.
  pinMode(SD_CS_PIN, OUTPUT);
  digitalWrite(SD_CS_PIN, HIGH);

  _webFilesReady = LittleFS.begin();

  // Probe the card exactly once. There is no retry loop anywhere: a board
  // without a card must boot normally and run entirely from RAM/LittleFS.
  const uint32_t startedAt = millis();
  _sdReady = SD.begin(SD_CS_PIN, SPI_QUARTER_SPEED);
  _sdProbeMs = millis() - startedAt;

  if (_sdReady && _webFilesReady) {
    migrateLegacyFile("/block.txt");
    migrateLegacyFile("/fan.json");
  }
}

// Older firmware kept these two files in LittleFS; move them to the card the
// first time one is present, then drop the flash copy.
void StorageManager::migrateLegacyFile(const char* path) {
  if (SD.exists(path) || !LittleFS.exists(path)) return;

  File source = LittleFS.open(path, "r");
  File target = SD.open(path, "w");
  if (!source || !target) {
    if (source) source.close();
    if (target) target.close();
    return;
  }

  uint8_t buffer[128];
  bool ok = true;
  while (source.available()) {
    const size_t count = source.read(buffer, sizeof(buffer));
    if (count && target.write(buffer, count) != count) {
      ok = false;
      break;
    }
  }
  target.flush();
  ok = ok && !target.getWriteError() && target.size() == source.size();
  source.close();
  target.close();
  if (ok) LittleFS.remove(path);
  else SD.remove(path);
}
