#pragma once

#include <cstdint>

#include "BaseScreen.h"

namespace re {

// Holds a small fixed set of screens and forwards calls to the active one.
class ScreenManager {
 public:
  static constexpr int kMaxScreens = 8;

  // Returns the index of the added screen, or -1 if full.
  int add(BaseScreen* screen);
  bool setActive(int index, uint32_t now);
  BaseScreen* active() const { return active_ >= 0 ? screens_[active_] : nullptr; }
  int activeIndex() const { return active_; }
  int count() const { return count_; }
  BaseScreen* at(int i) const { return i >= 0 && i < count_ ? screens_[i] : nullptr; }

 private:
  BaseScreen* screens_[kMaxScreens] = {};
  int count_ = 0;
  int active_ = -1;
};

}  // namespace re
