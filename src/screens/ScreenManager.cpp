#include "ScreenManager.h"

namespace re {

int ScreenManager::add(BaseScreen* screen) {
  if (!screen || count_ >= kMaxScreens) return -1;
  screens_[count_] = screen;
  return count_++;
}

bool ScreenManager::setActive(int index, uint32_t now) {
  if (index < 0 || index >= count_) return false;
  if (index == active_) return true;
  if (active_ >= 0) screens_[active_]->onExit(now);
  active_ = index;
  screens_[active_]->onEnter(now);
  return true;
}

}  // namespace re
