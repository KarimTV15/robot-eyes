#include "SoakDriver.h"
#include "../../screens/DashboardScreen.h"

#include <cmath>
#include <cstdio>

#include "config.h"
#include "system/App.h"

namespace re {

void SoakDriver::addKey(uint32_t t, bool pressed, int x, int y) {
  if (keyCount_ >= 24) return;
  keys_[keyCount_++] = Key{t, pressed, static_cast<int16_t>(x), static_cast<int16_t>(y)};
}

void SoakDriver::violation(const char* msg) {
  if (stats_.violations == 0) std::snprintf(stats_.firstViolation, sizeof(stats_.firstViolation), "%s", msg);
  ++stats_.violations;
}

void SoakDriver::startAction(uint32_t now, App& app) {
  keyCount_ = 0;
  actionStart_ = now;
  active_ = true;
  quiet_ = false;
  quietPhase_ = -1;
  ++stats_.actions;
  auto randomPoint = [&](int& x, int& y) {
    float a = rng_.range(0.0f, 6.2831853f);
    float r = std::sqrt(rng_.next01()) * 140.0f;
    x = static_cast<int>(cfg::kDisplayCenterX + std::cos(a) * r);
    y = static_cast<int>(cfg::kDisplayCenterY + std::sin(a) * r);
  };
  int x, y;
  randomPoint(x, y);
  uint32_t end = 0;
  float pick = rng_.next01();
  // Navigation tour: every 7th action on the eyes swipes left or right (opens
  // the dashboard); there actions open sections or go back, the list is
  // scrolled and tapped, the other sections get taps and back swipes.
  const ScreenId screen = app.activeScreen();
  const bool onEyes = screen == ScreenId::Eyes;
  const bool onList = screen == ScreenId::Todo;
  const bool onDash = screen == ScreenId::Dashboard;
  const bool tour = (stats_.actions % 7) == 0 && onEyes;
  if (onDash && pick < 0.55f) {  // open a section by tapping its tile
    const Rect r = DashboardScreen::tileRect(static_cast<ui::Section>(rng_.rangeInt(0, ui::kSectionCount - 1)));
    x = (r.x0 + r.x1) / 2 + rng_.rangeInt(-20, 20);
    y = (r.y0 + r.y1) / 2 + rng_.rangeInt(-15, 15);
    pick = 0.0f;  // tap below
  }

  if (tour || (!onEyes && !onDash && !onList && pick >= 0.6f) || (onList && pick < 0.25f) ||
      (onDash && pick >= 0.8f)) {  // horizontal navigation swipe
    const int dir = rng_.next01() < 0.5f ? -1 : 1;
    const int len = rng_.rangeInt(110, 160);
    const uint32_t dur = rng_.rangeU32(140, 300);
    x = static_cast<int>(cfg::kDisplayCenterX) - dir * len / 2;
    y = static_cast<int>(cfg::kDisplayCenterY) + rng_.rangeInt(-30, 30);
    addKey(0, true, x, y);
    addKey(dur, true, x + dir * len, y);
    addKey(dur + 10, false, x + dir * len, y);
    end = dur + 10;
    ++stats_.swipes;
  } else if (onList && pick < 0.6f) {  // vertical drag: scroll the list
    const int dy = rng_.rangeInt(-160, 160);
    const uint32_t dur = rng_.rangeU32(200, 700);
    x = static_cast<int>(cfg::kDisplayCenterX) + rng_.rangeInt(-40, 40);
    y = static_cast<int>(cfg::kDisplayCenterY) - dy / 2;
    addKey(0, true, x, y);
    addKey(dur, true, x, y + dy);
    addKey(dur + 10, false, x, y + dy);
    end = dur + 10;
    ++stats_.drags;
  } else if (pick < 0.24f) {  // tap
    uint32_t hold = rng_.rangeU32(50, 160);
    addKey(0, true, x, y);
    addKey(hold, false, x, y);
    end = hold;
    ++stats_.taps;
  } else if (pick < 0.34f) {  // double tap
    addKey(0, true, x, y);
    addKey(70, false, x, y);
    addKey(70 + rng_.rangeU32(80, 200), true, x + 3, y + 2);
    addKey(keys_[2].t + 70, false, x + 3, y + 2);
    end = keys_[3].t;
    ++stats_.doubleTaps;
  } else if (pick < 0.42f) {  // long press with tiny jitter
    uint32_t hold = rng_.rangeU32(900, 2500);
    addKey(0, true, x, y);
    addKey(hold / 2, true, x + rng_.rangeInt(-3, 3), y + rng_.rangeInt(-3, 3));
    addKey(hold, false, x, y);
    end = hold;
    ++stats_.longPresses;
  } else if (pick < 0.54f) {  // slow drag (eye following)
    uint32_t dur = rng_.rangeU32(400, 2500);
    addKey(0, true, x, y);
    int segments = rng_.rangeInt(2, 5);
    for (int i = 1; i <= segments; ++i) {
      int nx, ny;
      randomPoint(nx, ny);
      addKey(dur * static_cast<uint32_t>(i) / static_cast<uint32_t>(segments + 1), true, nx, ny);
    }
    int ex, ey;
    randomPoint(ex, ey);
    addKey(dur, true, ex, ey);
    addKey(dur + 20, false, ex, ey);
    end = dur + 20;
    ++stats_.drags;
  } else if (pick < 0.64f) {  // swipe
    static const int dirs[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    int d = rng_.rangeInt(0, 3);
    int len = rng_.rangeInt(80, 150);
    uint32_t dur = rng_.rangeU32(120, 350);
    x = static_cast<int>(cfg::kDisplayCenterX) - dirs[d][0] * len / 2;
    y = static_cast<int>(cfg::kDisplayCenterY) - dirs[d][1] * len / 2;
    addKey(0, true, x, y);
    addKey(dur, true, x + dirs[d][0] * len, y + dirs[d][1] * len);
    addKey(dur + 10, false, x + dirs[d][0] * len, y + dirs[d][1] * len);
    end = dur + 10;
    ++stats_.swipes;
  } else if (pick < 0.69f) {  // rapid taps
    uint32_t t = 0;
    for (int i = 0; i < 5; ++i) {
      addKey(t, true, x, y);
      addKey(t + 60, false, x, y);
      t += 60 + 110;
    }
    end = t;
    ++stats_.rapidTaps;
  } else if (pick < 0.84f) {  // console command
    char line[48];
    const float c = rng_.next01();
    if (c < 0.40f) {
      Emotion e = static_cast<Emotion>(rng_.rangeInt(0, kPublicEmotionCount - 1));
      std::snprintf(line, sizeof(line), "emo %s", emotionName(e));
    } else if (c < 0.60f) {
      std::snprintf(line, sizeof(line), "look %.2f %.2f", rng_.range(-1.0f, 1.0f), rng_.range(-1.0f, 1.0f));
    } else if (c < 0.70f) {
      std::snprintf(line, sizeof(line), "blink");
    } else if (c < 0.76f) {
      std::snprintf(line, sizeof(line), "demo");
    } else if (c < 0.82f) {
      std::snprintf(line, sizeof(line), "sleep");
    } else if (c < 0.90f) {
      std::snprintf(line, sizeof(line), "wake");
    } else if (c < 0.94f) {
      std::snprintf(line, sizeof(line), "reset");
    } else {
      std::snprintf(line, sizeof(line), "emo neutral");
    }
    app.executeLine(line);
    end = 0;
    ++stats_.commands;
  } else if (pick < 0.95f) {  // short pause
    end = rng_.rangeU32(2000, 12000);
    quiet_ = true;
  } else {  // long pause: minutes without input - the robot must stay as it is
    end = rng_.rangeU32(60000, 180000);
    quiet_ = true;
    ++stats_.longPauses;
  }
  actionEnd_ = now + end + rng_.rangeU32(250, 2500);
}

void SoakDriver::step(uint32_t nowMs, DesktopTouch& touch, App& app) {
  if (!active_ || static_cast<int32_t>(nowMs - actionEnd_) >= 0) startAction(nowMs, app);
  const uint32_t elapsed = nowMs - actionStart_;
  int idx = -1;
  for (int i = 0; i < keyCount_; ++i)
    if (keys_[i].t <= elapsed) idx = i;
  if (idx < 0) {
    touch.set(false, touch.current().x, touch.current().y);
    return;
  }
  const Key& k = keys_[idx];
  int x = k.x, y = k.y;
  if (k.pressed && idx + 1 < keyCount_ && keys_[idx + 1].pressed) {
    const Key& n = keys_[idx + 1];
    float t = static_cast<float>(elapsed - k.t) / static_cast<float>(n.t - k.t);
    x = static_cast<int>(k.x + (n.x - k.x) * t);
    y = static_cast<int>(k.y + (n.y - k.y) * t);
  }
  touch.set(k.pressed, x, y);
}

void SoakDriver::check(uint32_t nowMs, App& app) {
  // To-do list shown (or a screen transition): the eyes are paused. Check the
  // list instead and restart the eyes' state timers.
  const ScreenId screen = app.activeScreen();
  const bool todo = screen == ScreenId::Todo;
  if (todo && !onTodo_) ++stats_.todoVisits;
  onTodo_ = todo;
  if (screen != ScreenId::Eyes && screen != lastScreen_) ++stats_.menuVisits;
  lastScreen_ = screen;
  if (screen != ScreenId::Eyes || app.inTransition()) {
    const float sc = app.todo().scroll();
    if (!std::isfinite(sc) || sc < -400.0f || sc > app.todo().maxScroll() + 400.0f) violation("to-do scroll out of range");
    stateSince_ = nowMs;
    return;
  }
  EyesScreen& eyes = app.eyes();
  const BehaviorController& b = eyes.behavior();
  const int s = static_cast<int>(b.state());
  if (s != lastState_) {
    if (s == static_cast<int>(BehaviorState::Sleeping)) ++stats_.sleeps;
    if (lastState_ == static_cast<int>(BehaviorState::Sleeping)) ++stats_.wakes;
    lastState_ = s;
    stateSince_ = nowMs;
  }
  const uint32_t inState = nowMs - stateSince_;
  char msg[160];
  switch (b.state()) {
    case BehaviorState::Boot:
      if (inState > 3000) violation("stuck in BOOT");
      break;
    case BehaviorState::Waking:
      if (inState > 4000) violation("stuck in WAKING");
      break;
    case BehaviorState::EnteringSleep:
      if (inState > cfg::kFallAsleepCloseMs + 1500) violation("stuck in ENTERING_SLEEP");
      break;
    case BehaviorState::Awake:
    case BehaviorState::Idle:
    case BehaviorState::Reacting:
      if (b.state() == BehaviorState::Reacting && inState > 30000) violation("stuck in REACTING");
      break;
    case BehaviorState::Sleeping:
      break;
  }
  // Sleep is manual: while no input arrives, the sleep phase may only finish
  // a transition that a double tap started (entering -> sleeping, waking ->
  // awake), never begin one.
  const int phase = static_cast<int>(b.sleepPhase());
  if (quiet_ && !app.inTransition()) {
    if (quietPhase_ < 0) {
      quietPhase_ = phase;
    } else if (phase != quietPhase_) {
      const bool finishing = (quietPhase_ == static_cast<int>(SleepPhase::EnteringSleep) &&
                              phase == static_cast<int>(SleepPhase::Sleeping)) ||
                             (quietPhase_ == static_cast<int>(SleepPhase::Waking) &&
                              phase == static_cast<int>(SleepPhase::Awake));
      if (!finishing) {
        std::snprintf(msg, sizeof(msg), "sleep phase changed without input (%s -> %s)",
                      sleepPhaseName(static_cast<SleepPhase>(quietPhase_)),
                      sleepPhaseName(static_cast<SleepPhase>(phase)));
        violation(msg);
      }
      quietPhase_ = phase;
    }
  }
  // The display never goes dark after boot, asleep or not.
  if (b.state() != BehaviorState::Boot && b.backlightLevel() < cfg::kBacklightSleepMin - 0.001f)
    violation("backlight below the sleep minimum");
  const FrameState fs = eyes.engine().computeFrame();
  for (int i = 0; i < 2; ++i) {
    const EyeFrame& e = fs.eyes[i];
    if (!std::isfinite(e.cx) || !std::isfinite(e.cy) || !std::isfinite(e.halfW) || !std::isfinite(e.halfH)) {
      violation("non-finite eye geometry");
      continue;
    }
    float r = eyeMaxRadius(e, cfg::kDisplayCenterX, cfg::kDisplayCenterY);
    if (r > cfg::kSafeRadius + 0.05f) {
      std::snprintf(msg, sizeof(msg), "eye %d outside safe circle (%.2f > %.2f), emotion %s", i, r,
                    cfg::kSafeRadius, emotionName(eyes.engine().emotion()));
      violation(msg);
    }
  }
  if (static_cast<int>(eyes.engine().emotion()) >= kEmotionCount) violation("invalid emotion");
}

}  // namespace re
