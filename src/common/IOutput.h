#pragma once

#include <cstdint>

namespace re {

// Text sink for console replies (Serial on the ESP32, stdout on desktop).
class IOutput {
 public:
  virtual ~IOutput() = default;
  virtual void write(const char* text) = 0;
};

// Optional memory information supplied by the platform.
struct MemoryInfo {
  bool available = false;
  uint32_t psramTotal = 0;
  uint32_t psramFree = 0;
  uint32_t heapFree = 0;
  uint32_t heapMinFree = 0;
  bool framebufferInPsram = false;
};

class ISystemInfo {
 public:
  virtual ~ISystemInfo() = default;
  virtual MemoryInfo memory() const = 0;
  virtual const char* platformName() const = 0;
};

}  // namespace re
