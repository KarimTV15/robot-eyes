// ISettings on the ESP32: NVS (Preferences, namespace "robot"). Written only
// when a value changes (robot button or console), never per frame.
#pragma once

#include <Preferences.h>

#include "common/ISettings.h"

namespace re {

class Esp32Settings : public ISettings {
 public:
  bool begin() { return ok_ = prefs_.begin("robot", false); }
  uint32_t getU32(const char* key, uint32_t fallback) override {
    return ok_ ? prefs_.getULong(key, fallback) : fallback;
  }
  void setU32(const char* key, uint32_t value) override {
    if (ok_) prefs_.putULong(key, value);
  }

  // Strings (Wi-Fi networks, Spotify login; ESP32 only, SPOTIFY_COVER.md).
  bool getStr(const char* key, char* out, size_t cap) {
    if (cap == 0) return false;
    out[0] = '\0';
    if (!ok_ || !prefs_.isKey(key)) return false;
    return prefs_.getString(key, out, cap) > 0;
  }
  void setStr(const char* key, const char* value) {
    if (ok_) prefs_.putString(key, value);
  }
  void remove(const char* key) {
    if (ok_ && prefs_.isKey(key)) prefs_.remove(key);
  }

 private:
  Preferences prefs_;
  bool ok_ = false;
};

}  // namespace re
