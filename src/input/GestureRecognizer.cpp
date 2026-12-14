#include "GestureRecognizer.h"

#include <cmath>

#include "config.h"

namespace re {

const char* gestureName(GestureType t) {
  switch (t) {
    case GestureType::None: return "none";
    case GestureType::TouchDown: return "down";
    case GestureType::TouchUp: return "up";
    case GestureType::Tap: return "tap";
    case GestureType::DoubleTap: return "doubletap";
    case GestureType::LongPressStart: return "longpress";
    case GestureType::LongPressEnd: return "longpress-end";
    case GestureType::DragStart: return "drag";
    case GestureType::DragEnd: return "drag-end";
    case GestureType::Swipe: return "swipe";
    case GestureType::RapidTaps: return "rapidtaps";
  }
  return "?";
}

const char* swipeDirName(SwipeDir d) {
  switch (d) {
    case SwipeDir::None: return "none";
    case SwipeDir::Left: return "left";
    case SwipeDir::Right: return "right";
    case SwipeDir::Up: return "up";
    case SwipeDir::Down: return "down";
  }
  return "?";
}

GestureRecognizer::GestureRecognizer() { reset(); }

void GestureRecognizer::reset() {
  head_ = 0;
  count_ = 0;
  rawPressed_ = false;
  rawChangeMs_ = 0;
  lastRaw_ = TouchSample{};
  pressed_ = false;
  suppressed_ = false;
  pressMs_ = 0;
  start_ = Vec2{};
  smooth_ = Vec2{};
  maxDist_ = 0.0f;
  moved_ = false;
  longPress_ = false;
  tapCount_ = 0;
  lastTapMs_ = 0;
  tapSeqStartMs_ = 0;
  rapidActive_ = false;
  rapidExtra_ = 0;
}

void GestureRecognizer::push(GestureType t, uint32_t now, SwipeDir d, uint8_t count) {
  if (count_ == kQueueSize) {  // drop the oldest event rather than growing
    head_ = (head_ + 1) % kQueueSize;
    --count_;
  }
  GestureEvent& e = queue_[(head_ + count_) % kQueueSize];
  e.type = t;
  e.dir = d;
  e.count = count;
  e.timeMs = now;
  if (t == GestureType::Tap || t == GestureType::DoubleTap || t == GestureType::RapidTaps) {
    e.x = static_cast<int16_t>(lastTapPos_.x);
    e.y = static_cast<int16_t>(lastTapPos_.y);
  } else {
    e.x = static_cast<int16_t>(smooth_.x);
    e.y = static_cast<int16_t>(smooth_.y);
  }
  ++count_;
}

bool GestureRecognizer::poll(GestureEvent& out) {
  if (count_ == 0) return false;
  out = queue_[head_];
  head_ = (head_ + 1) % kQueueSize;
  --count_;
  return true;
}

void GestureRecognizer::suppressUntilRelease() {
  if (pressed_ || rawPressed_) suppressed_ = true;
  longPress_ = false;
  tapCount_ = 0;
}

void GestureRecognizer::flushTaps(uint32_t now) {
  if (tapCount_ <= 0) return;
  push(tapCount_ == 1 ? GestureType::Tap : GestureType::DoubleTap, now, SwipeDir::None,
       static_cast<uint8_t>(tapCount_));
  tapCount_ = 0;
}

void GestureRecognizer::onPress(uint32_t now) {
  pressed_ = true;
  pressMs_ = rawChangeMs_;
  start_ = Vec2{static_cast<float>(lastRaw_.x), static_cast<float>(lastRaw_.y)};
  smooth_ = start_;
  maxDist_ = 0.0f;
  moved_ = false;
  longPress_ = false;
  if (tapCount_ > 0 && pressMs_ - lastTapMs_ > cfg::kMultiTapGapMs) flushTaps(now);
  push(GestureType::TouchDown, now);
}

void GestureRecognizer::onRelease(uint32_t now) {
  const uint32_t releaseMs = rawChangeMs_;
  const uint32_t duration = releaseMs - pressMs_;
  pressed_ = false;
  push(GestureType::TouchUp, now);

  if (suppressed_) {
    suppressed_ = false;
    moved_ = false;
    longPress_ = false;
    tapCount_ = 0;
    return;
  }
  if (longPress_) {
    longPress_ = false;
    push(GestureType::LongPressEnd, now);
    if (moved_) push(GestureType::DragEnd, now);
    moved_ = false;
    return;
  }
  if (moved_) {
    moved_ = false;
    float dx = static_cast<float>(lastRaw_.x) - start_.x;
    float dy = static_cast<float>(lastRaw_.y) - start_.y;
    float adx = std::fabs(dx), ady = std::fabs(dy);
    float dist = std::sqrt(dx * dx + dy * dy);
    if (dist >= cfg::kSwipeMinDistPx && duration <= cfg::kSwipeMaxMs) {
      SwipeDir dir = SwipeDir::None;
      if (adx >= ady * cfg::kSwipeAxisRatio) dir = dx < 0 ? SwipeDir::Left : SwipeDir::Right;
      else if (ady >= adx * cfg::kSwipeAxisRatio) dir = dy < 0 ? SwipeDir::Up : SwipeDir::Down;
      if (dir != SwipeDir::None) push(GestureType::Swipe, now, dir);
    }
    push(GestureType::DragEnd, now);
    return;
  }
  if (duration > cfg::kTapMaxMs) return;  // a hold that was neither tap nor long press

  // --- tap sequence handling ---
  if (rapidActive_) {
    // Taps continuing a rapid-tap burst never turn into single/double taps;
    // every further kRapidTapCount taps re-trigger the rapid reaction.
    const uint32_t gap = pressMs_ - lastTapMs_;
    if (gap <= cfg::kMultiTapGapMs) {
      lastTapMs_ = releaseMs;
      if (++rapidExtra_ >= cfg::kRapidTapCount) {
        rapidExtra_ = 0;
        push(GestureType::RapidTaps, now, SwipeDir::None, static_cast<uint8_t>(cfg::kRapidTapCount));
      }
      return;
    }
    rapidActive_ = false;
  }
  if (tapCount_ > 0) {
    const uint32_t gap = pressMs_ - lastTapMs_;
    float ddx = start_.x - lastTapPos_.x, ddy = start_.y - lastTapPos_.y;
    float d = std::sqrt(ddx * ddx + ddy * ddy);
    if (gap < cfg::kMultiTapMinGapMs) return;  // bounce: ignore
    if (gap <= cfg::kMultiTapGapMs && d <= cfg::kMultiTapMaxDistPx) {
      ++tapCount_;
    } else {
      flushTaps(now);
      tapCount_ = 1;
      tapSeqStartMs_ = pressMs_;
    }
  } else {
    tapCount_ = 1;
    tapSeqStartMs_ = pressMs_;
  }
  lastTapMs_ = releaseMs;
  lastTapPos_ = start_;

  if (tapCount_ >= cfg::kRapidTapCount && releaseMs - tapSeqStartMs_ <= cfg::kRapidTapWindowMs) {
    push(GestureType::RapidTaps, now, SwipeDir::None, static_cast<uint8_t>(tapCount_));
    tapCount_ = 0;
    rapidActive_ = true;
    rapidExtra_ = 0;
  }
}

void GestureRecognizer::update(const TouchSample& sample, uint32_t nowMs) {
  const uint32_t dt = nowMs - lastUpdateMs_;
  lastUpdateMs_ = nowMs;

  if (sample.pressed) lastRaw_ = sample;
  if (sample.pressed != rawPressed_) {
    rawPressed_ = sample.pressed;
    rawChangeMs_ = nowMs;
  }

  if (!pressed_ && rawPressed_ && nowMs - rawChangeMs_ >= cfg::kTouchPressDebounceMs) {
    onPress(nowMs);
  } else if (pressed_ && !rawPressed_ && nowMs - rawChangeMs_ >= cfg::kTouchReleaseDebounceMs) {
    onRelease(nowMs);
  }

  if (pressed_) {
    const Vec2 raw{static_cast<float>(lastRaw_.x), static_cast<float>(lastRaw_.y)};
    float alpha = 1.0f;
    if constexpr (cfg::kTouchSmoothingMs > 0.0f) alpha = 1.0f - std::exp(-static_cast<float>(dt) / cfg::kTouchSmoothingMs);
    smooth_.x += (raw.x - smooth_.x) * alpha;
    smooth_.y += (raw.y - smooth_.y) * alpha;
    float dx = raw.x - start_.x, dy = raw.y - start_.y;
    float dist = std::sqrt(dx * dx + dy * dy);
    if (dist > maxDist_) maxDist_ = dist;
    if (!suppressed_) {
      if (!moved_ && maxDist_ > cfg::kTapMoveTolerancePx) {
        moved_ = true;
        flushTaps(nowMs);
        tapCount_ = 0;
        if (!longPress_) push(GestureType::DragStart, nowMs);
      }
      if (!moved_ && !longPress_ && nowMs - pressMs_ >= cfg::kLongPressMs) {
        flushTaps(nowMs);
        longPress_ = true;
        push(GestureType::LongPressStart, nowMs);
      }
    }
  } else if (tapCount_ > 0 && !rawPressed_ && nowMs - lastTapMs_ > cfg::kMultiTapGapMs) {
    flushTaps(nowMs);
  }
}

}  // namespace re
