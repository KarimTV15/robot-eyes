// Minimal touch handling for the menu screens: an immediate tap on release
// (no double-tap wait, so buttons react at once) and horizontal swipes.
// The eyes keep using the full GestureRecognizer.
#pragma once

#include <cstdint>

#include "../common/Types.h"
#include "config.h"

namespace re {

class TapSwipe {
 public:
  enum class Event : uint8_t { None, Tap, SwipeLeft, SwipeRight };

  // Feed every touch sample. Returns the event finished by this sample.
  Event update(const TouchSample& s, uint32_t now) {
    if (suppress_) {
      if (!s.pressed) suppress_ = false;
      down_ = false;
      return Event::None;
    }
    if (s.pressed) {
      if (!down_) {
        down_ = true;
        startX_ = lastX_ = s.x;
        startY_ = lastY_ = s.y;
        downMs_ = now;
        moved_ = false;
      } else {
        lastX_ = s.x;
        lastY_ = s.y;
        const int dx = s.x - startX_, dy = s.y - startY_;
        if (static_cast<float>(dx * dx + dy * dy) > cfg::kTapMoveTolerancePx * cfg::kTapMoveTolerancePx) moved_ = true;
      }
      return Event::None;
    }
    if (!down_) return Event::None;
    down_ = false;
    const int dx = lastX_ - startX_, dy = lastY_ - startY_;
    const uint32_t dt = now - downMs_;
    const int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    if (static_cast<float>(adx) >= cfg::kSwipeMinDistPx && static_cast<float>(adx) > static_cast<float>(ady) * cfg::kSwipeAxisRatio &&
        dt <= cfg::kSwipeMaxMs)
      return dx < 0 ? Event::SwipeLeft : Event::SwipeRight;
    if (!moved_ && dt <= cfg::kMenuTapMaxMs) {
      tapX_ = startX_;
      tapY_ = startY_;
      return Event::Tap;
    }
    return Event::None;
  }

  void suppressUntilRelease() {
    suppress_ = true;
    down_ = false;
  }
  bool down() const { return down_; }
  bool moved() const { return moved_; }
  int startX() const { return startX_; }
  int startY() const { return startY_; }
  int x() const { return lastX_; }
  int y() const { return lastY_; }
  uint32_t downMs() const { return downMs_; }
  int tapX() const { return tapX_; }
  int tapY() const { return tapY_; }

 private:
  bool down_ = false;
  bool moved_ = false;
  bool suppress_ = false;
  int startX_ = 0, startY_ = 0, lastX_ = 0, lastY_ = 0;
  int tapX_ = 0, tapY_ = 0;
  uint32_t downMs_ = 0;
};

}  // namespace re
