// Small persistent settings (survive a restart): NVS on the ESP32, a file
// next to the emulator on the desktop. Keys are short ASCII names.
#pragma once

#include <cstdint>

namespace re {

class ISettings {
 public:
  virtual ~ISettings() = default;
  virtual uint32_t getU32(const char* key, uint32_t fallback) = 0;
  virtual void setU32(const char* key, uint32_t value) = 0;
};

}  // namespace re
