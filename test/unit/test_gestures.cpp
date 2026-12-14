#include <vector>

#include "config.h"
#include "input/GestureRecognizer.h"
#include "test_framework.h"

using namespace re;

namespace {

struct Feeder {
  GestureRecognizer g;
  uint32_t t = 1000;
  std::vector<GestureEvent> events;

  void step(bool pressed, int x, int y, uint32_t ms, uint32_t dt = 5) {
    for (uint32_t e = 0; e < ms; e += dt) {
      t += dt;
      TouchSample s;
      s.pressed = pressed;
      s.x = static_cast<int16_t>(x);
      s.y = static_cast<int16_t>(y);
      g.update(s, t);
      GestureEvent ev;
      while (g.poll(ev)) events.push_back(ev);
    }
  }
  void hold(int x, int y, uint32_t ms) { step(true, x, y, ms); }
  void up(uint32_t ms) { step(false, 0, 0, ms); }
  void moveLinear(int x0, int y0, int x1, int y1, uint32_t ms) {
    const uint32_t n = ms / 5;
    for (uint32_t i = 1; i <= n; ++i) {
      int x = x0 + (x1 - x0) * static_cast<int>(i) / static_cast<int>(n);
      int y = y0 + (y1 - y0) * static_cast<int>(i) / static_cast<int>(n);
      step(true, x, y, 5);
    }
  }
  int count(GestureType type) const {
    int n = 0;
    for (const GestureEvent& e : events) n += e.type == type ? 1 : 0;
    return n;
  }
  const GestureEvent* find(GestureType type) const {
    for (const GestureEvent& e : events)
      if (e.type == type) return &e;
    return nullptr;
  }
};

}  // namespace

TEST_CASE("unit", gesture_single_tap) {
  Feeder f;
  f.hold(100, 120, 80);
  f.up(30);
  CHECK(f.count(GestureType::TouchDown) == 1);
  CHECK(f.count(GestureType::Tap) == 0);  // still waiting for a possible second tap
  f.up(cfg::kMultiTapGapMs + 50);
  CHECK(f.count(GestureType::TouchUp) == 1);
  CHECK(f.count(GestureType::Tap) == 1);
  CHECK(f.count(GestureType::DoubleTap) == 0);
  const GestureEvent* tap = f.find(GestureType::Tap);
  REQUIRE(tap != nullptr);
  CHECK(tap->x == 100 && tap->y == 120);
}

TEST_CASE("unit", gesture_double_tap) {
  Feeder f;
  f.hold(150, 150, 70);
  f.up(120);
  f.hold(153, 148, 70);
  f.up(cfg::kMultiTapGapMs + 60);
  CHECK(f.count(GestureType::DoubleTap) == 1);
  CHECK(f.count(GestureType::Tap) == 0);
}

TEST_CASE("unit", gesture_two_slow_taps_are_two_single_taps) {
  Feeder f;
  f.hold(150, 150, 70);
  f.up(cfg::kMultiTapGapMs + 200);
  f.hold(150, 150, 70);
  f.up(cfg::kMultiTapGapMs + 60);
  CHECK(f.count(GestureType::Tap) == 2);
  CHECK(f.count(GestureType::DoubleTap) == 0);
}

TEST_CASE("unit", gesture_far_apart_taps_are_not_double_tap) {
  Feeder f;
  f.hold(60, 180, 70);
  f.up(100);
  f.hold(300, 180, 70);
  f.up(cfg::kMultiTapGapMs + 60);
  CHECK(f.count(GestureType::DoubleTap) == 0);
  CHECK(f.count(GestureType::Tap) == 2);
}

TEST_CASE("unit", gesture_bounce_is_ignored) {
  // A release glitch shorter than the release debounce must not split the touch.
  Feeder f;
  f.hold(180, 180, 60);
  f.step(false, 0, 0, 15);  // 15 ms dropout (< release debounce)
  f.hold(180, 180, 60);
  f.up(cfg::kMultiTapGapMs + 80);
  CHECK(f.count(GestureType::TouchDown) == 1);
  CHECK(f.count(GestureType::Tap) == 1);
  CHECK(f.count(GestureType::DoubleTap) == 0);
}

TEST_CASE("unit", gesture_long_press_and_release) {
  Feeder f;
  f.hold(180, 180, cfg::kLongPressMs + 100);
  CHECK(f.count(GestureType::LongPressStart) == 1);
  CHECK(f.g.isLongPressing());
  CHECK(f.g.isFollowing());
  f.hold(182, 179, 500);  // small jitter keeps the long press
  CHECK(f.count(GestureType::LongPressEnd) == 0);
  f.up(100);
  CHECK(f.count(GestureType::LongPressEnd) == 1);
  CHECK(f.count(GestureType::Tap) == 0);
  CHECK(!f.g.isLongPressing());
}

TEST_CASE("unit", gesture_long_press_cancelled_by_movement) {
  Feeder f;
  f.hold(100, 180, 100);
  f.moveLinear(100, 180, 200, 180, 400);  // slow drag before the long press time
  f.hold(200, 180, cfg::kLongPressMs);
  CHECK(f.count(GestureType::LongPressStart) == 0);
  CHECK(f.count(GestureType::DragStart) == 1);
  CHECK(f.g.isDragging());
  f.up(100);
  CHECK(f.count(GestureType::DragEnd) == 1);
  CHECK(f.count(GestureType::Swipe) == 0);  // too slow for a swipe
  CHECK(f.count(GestureType::Tap) == 0);
}

TEST_CASE("unit", gesture_swipes_all_directions) {
  struct Case {
    int x0, y0, x1, y1;
    SwipeDir dir;
  };
  const Case cases[] = {{250, 180, 120, 185, SwipeDir::Left},
                        {120, 180, 250, 175, SwipeDir::Right},
                        {180, 250, 186, 120, SwipeDir::Up},
                        {180, 120, 175, 250, SwipeDir::Down}};
  for (const Case& c : cases) {
    Feeder f;
    f.hold(c.x0, c.y0, 15);
    f.moveLinear(c.x0, c.y0, c.x1, c.y1, 150);
    f.up(60);
    const GestureEvent* s = f.find(GestureType::Swipe);
    CHECK(s != nullptr);
    if (s) CHECK_MSG(s->dir == c.dir, "expected %s got %s", swipeDirName(c.dir), swipeDirName(s->dir));
  }
  // Diagonal: no clear dominant axis -> no swipe.
  Feeder f;
  f.hold(120, 120, 15);
  f.moveLinear(120, 120, 220, 220, 150);
  f.up(60);
  CHECK(f.count(GestureType::Swipe) == 0);
}

TEST_CASE("unit", gesture_rapid_taps) {
  Feeder f;
  for (int i = 0; i < cfg::kRapidTapCount; ++i) {
    f.hold(180, 180, 60);
    f.up(110);
  }
  CHECK(f.count(GestureType::RapidTaps) == 1);
  // Continued tapping stays a rapid-tap burst (no single/double taps).
  for (int i = 0; i < cfg::kRapidTapCount; ++i) {
    f.hold(180, 180, 60);
    f.up(110);
  }
  CHECK(f.count(GestureType::RapidTaps) == 2);
  f.up(cfg::kMultiTapGapMs + 100);
  CHECK(f.count(GestureType::DoubleTap) == 0);  // rapid taps replace double taps
  CHECK(f.count(GestureType::Tap) == 0);
  // After a pause, a tap is a normal tap again.
  f.hold(180, 180, 60);
  f.up(cfg::kMultiTapGapMs + 100);
  CHECK(f.count(GestureType::Tap) == 1);
}

TEST_CASE("unit", gesture_suppress_until_release) {
  Feeder f;
  f.hold(180, 180, 30);
  f.g.suppressUntilRelease();
  f.hold(180, 180, cfg::kLongPressMs + 200);
  CHECK(f.count(GestureType::LongPressStart) == 0);
  CHECK(!f.g.isFollowing());
  f.up(cfg::kMultiTapGapMs + 100);
  CHECK(f.count(GestureType::Tap) == 0);
  CHECK(f.count(GestureType::TouchUp) == 1);
  // The next touch works normally again.
  f.hold(180, 180, 70);
  f.up(cfg::kMultiTapGapMs + 100);
  CHECK(f.count(GestureType::Tap) == 1);
}

TEST_CASE("unit", gesture_position_is_smoothed) {
  Feeder f;
  f.hold(100, 180, 50);
  f.moveLinear(100, 180, 101, 180, 10);
  f.step(true, 200, 180, 5);  // sudden jump of one sample
  Vec2 p = f.g.position();
  CHECK(p.x > 101.0f && p.x < 200.0f);  // filtered, not jumping
  f.hold(200, 180, 300);
  CHECK_NEAR(f.g.position().x, 200.0f, 1.0);
}

TEST_CASE("unit", gesture_queue_does_not_overflow) {
  GestureRecognizer g;
  uint32_t t = 0;
  for (int i = 0; i < 200; ++i) {  // never polled
    TouchSample s;
    s.pressed = (i % 4) < 2;
    s.x = 180;
    s.y = 180;
    t += 30;
    g.update(s, t);
  }
  GestureEvent ev;
  int n = 0;
  while (g.poll(ev)) ++n;
  CHECK(n <= 16);
  CHECK(n > 0);
}
