// Platform independent gesture recognition from raw touch samples.
// Used unchanged by the emulator (mouse) and the firmware (CST816).
#pragma once

#include <cstdint>

#include "../common/Types.h"

namespace re {

enum class GestureType : uint8_t {
  None = 0,
  TouchDown,       // finger accepted (after debounce)
  TouchUp,         // finger released (after debounce)
  Tap,             // single tap (emitted after the double-tap window)
  DoubleTap,
  LongPressStart,
  LongPressEnd,
  DragStart,       // finger moved beyond the tap tolerance
  DragEnd,
  Swipe,
  RapidTaps,       // several taps in quick succession
};

enum class SwipeDir : uint8_t { None = 0, Left, Right, Up, Down };

const char* gestureName(GestureType t);
const char* swipeDirName(SwipeDir d);

struct GestureEvent {
  GestureType type = GestureType::None;
  int16_t x = 0;
  int16_t y = 0;
  SwipeDir dir = SwipeDir::None;
  uint8_t count = 0;
  uint32_t timeMs = 0;
};

class GestureRecognizer {
 public:
  GestureRecognizer();

  void reset();

  // Feed one raw sample (already transformed into display coordinates).
  // Call regularly, also while not touched, so timeouts can fire.
  void update(const TouchSample& sample, uint32_t nowMs);

  // Pop the next pending event. Returns false when the queue is empty.
  bool poll(GestureEvent& out);

  // Ignore the current touch until it is released (used when a touch wakes
  // the robot so the same touch is not also interpreted as a tap).
  void suppressUntilRelease();

  bool isPressed() const { return pressed_; }
  bool isDragging() const { return pressed_ && moved_ && !suppressed_; }
  bool isLongPressing() const { return longPress_; }
  // Eyes should follow the finger.
  bool isFollowing() const { return pressed_ && !suppressed_ && (moved_ || longPress_); }
  Vec2 position() const { return smooth_; }
  Vec2 rawPosition() const { return Vec2{static_cast<float>(lastRaw_.x), static_cast<float>(lastRaw_.y)}; }

 private:
  void push(GestureType t, uint32_t now, SwipeDir d = SwipeDir::None, uint8_t count = 0);
  void onPress(uint32_t now);
  void onRelease(uint32_t now);
  void flushTaps(uint32_t now);

  static constexpr int kQueueSize = 16;
  GestureEvent queue_[kQueueSize];
  int head_ = 0;
  int count_ = 0;

  // Debounce state.
  bool rawPressed_ = false;
  uint32_t rawChangeMs_ = 0;
  TouchSample lastRaw_;

  bool pressed_ = false;
  bool suppressed_ = false;
  uint32_t pressMs_ = 0;
  uint32_t lastUpdateMs_ = 0;
  Vec2 start_;
  Vec2 smooth_;
  float maxDist_ = 0.0f;
  bool moved_ = false;
  bool longPress_ = false;

  // Tap sequence state.
  int tapCount_ = 0;
  uint32_t lastTapMs_ = 0;
  uint32_t tapSeqStartMs_ = 0;
  Vec2 lastTapPos_;
  bool rapidActive_ = false;  // inside a rapid-tap burst
  int rapidExtra_ = 0;
};

}  // namespace re
