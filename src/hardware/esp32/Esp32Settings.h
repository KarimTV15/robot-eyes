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

 private:
  Preferences prefs_;
  bool ok_ = false;
};

}  // namespace re
