#pragma once

#include <Arduino.h>
#include <FS.h>

// Owns the optional SD card and decides where small settings files live:
// the SD card when one is mounted, LittleFS (always present) otherwise.
// A missing card is a normal state here, never an error to retry.
class StorageManager {
public:
  void begin();

  bool sdReady() const { return _sdReady; }
  bool webFilesReady() const { return _webFilesReady; }

  // Filesystem for the blocklist, fan setting and other small files.
  fs::FS& persistFs();

  // How long the one boot-time SD probe took, for /api/health.
  uint32_t sdProbeMs() const { return _sdProbeMs; }

private:
  bool _sdReady = false;
  bool _webFilesReady = false;
  uint32_t _sdProbeMs = 0;

  void migrateLegacyFile(const char* path);
};

extern StorageManager storage;
