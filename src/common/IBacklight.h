#pragma once

namespace re {

class IBacklight {
 public:
  virtual ~IBacklight() = default;
  // level: 0 (off) .. 1 (full brightness)
  virtual void setLevel(float level) = 0;
  virtual float level() const = 0;
};

}  // namespace re
