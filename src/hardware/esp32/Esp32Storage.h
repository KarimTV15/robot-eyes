// Persistent storage on the ESP32: LittleFS on the "spiffs" data partition of
// default_16MB.csv (0xC90000, 3.4 MB), wrapped in a DualSlotStore so a power
// loss during a write can never destroy the last valid task snapshot.
#pragma once

#include <cstddef>
#include <cstdint>

#include "todo/DualSlotStore.h"

namespace re {

class LittleFsFiles : public IRawFiles {
 public:
  // Mounts LittleFS (formats it on first use). false if the partition is missing.
  bool begin();
  bool mounted() const { return mounted_; }
  bool readFile(const char* path, uint8_t* buffer, size_t capacity, size_t& length) override;
  bool writeFile(const char* path, const uint8_t* data, size_t length) override;
  size_t totalBytes() const;
  size_t usedBytes() const;

 private:
  bool mounted_ = false;
};

}  // namespace re
