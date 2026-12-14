#pragma once

#include <cstdint>

namespace re {

class IClock {
 public:
  virtual ~IClock() = default;
  virtual uint32_t millis() const = 0;
  virtual uint64_t micros() const = 0;
};

}  // namespace re
