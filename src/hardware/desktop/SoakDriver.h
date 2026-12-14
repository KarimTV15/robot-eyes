// Synthetic user for long-running stability tests. Produces realistic touch
// gestures (taps, double taps, long presses, drags, swipes, rapid taps),
// console commands and long pauses, and checks invariants of the running
// application every frame - among them that the robot never falls asleep or
// wakes up on its own (sleep is double-tap only, SLEEP_MODE.md).
#pragma once

#include <cstdint>

#include "../../common/Random.h"
#include "../../screens/BaseScreen.h"
#include "DesktopPlatform.h"

namespace re {

class App;

struct SoakStats {
  uint32_t actions = 0;
  uint32_t taps = 0;
  uint32_t doubleTaps = 0;
  uint32_t longPresses = 0;
  uint32_t drags = 0;
  uint32_t swipes = 0;
  uint32_t rapidTaps = 0;
  uint32_t commands = 0;
  uint32_t longPauses = 0;     // minutes without any input (must not cause sleep)
  uint32_t sleeps = 0;        // times the robot entered SLEEPING
  uint32_t wakes = 0;         // times it left SLEEPING
  uint32_t violations = 0;
  uint32_t todoVisits = 0;     // times the to-do list was opened
  uint32_t menuVisits = 0;     // dashboard / section screens entered
  char firstViolation[160] = {};
};

class SoakDriver {
 public:
  explicit SoakDriver(uint32_t seed) : rng_(seed) {}

  // Advance the synthetic user; writes the touch state into 'touch' and may
  // send console commands to the app.
  void step(uint32_t nowMs, DesktopTouch& touch, App& app);

  // Check application invariants; call once per rendered frame.
  void check(uint32_t nowMs, App& app);

  const SoakStats& stats() const { return stats_; }

 private:
  struct Key {
    uint32_t t;  // ms from action start
    bool pressed;
    int16_t x, y;
  };
  void startAction(uint32_t now, App& app);
  void addKey(uint32_t t, bool pressed, int x, int y);
  void violation(const char* msg);

  Random rng_;
  SoakStats stats_;
  Key keys_[24];
  int keyCount_ = 0;
  uint32_t actionStart_ = 0;
  uint32_t actionEnd_ = 0;
  bool active_ = false;
  int lastState_ = -1;
  bool quiet_ = false;          // current action is a pause without input
  int quietPhase_ = -1;         // sleep phase when the quiet pause began
  bool onTodo_ = false;
  ScreenId lastScreen_ = ScreenId::Eyes;
  uint32_t stateSince_ = 0;
};

}  // namespace re
