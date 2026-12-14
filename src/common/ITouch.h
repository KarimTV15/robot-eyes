#pragma once

#include "Types.h"

namespace re {

// Source of raw touch samples in display coordinates (before the configurable
// rotation / mirroring in TouchTransform).
class ITouch {
 public:
  virtual ~ITouch() = default;
  virtual TouchSample read() = 0;
};

}  // namespace re
