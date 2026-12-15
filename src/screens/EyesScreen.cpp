#include "EyesScreen.h"

#include <cstdio>

#include "config.h"

namespace re {

namespace {

bool sameColor(const Color& a, const Color& b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

bool sameRect(const Rect& a, const Rect& b) {
  return a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1;
}

bool sameEye(const EyeFrame& a, const EyeFrame& b) {
  return a.cx == b.cx && a.cy == b.cy && a.halfW == b.halfW && a.halfH == b.halfH &&
         a.radius == b.radius && a.upperLid == b.upperLid && a.upperLidAngle == b.upperLidAngle &&
         a.lowerLid == b.lowerLid && a.lowerLidAngle == b.lowerLidAngle && a.happy == b.happy &&
         a.heart == b.heart && a.rotation == b.rotation && a.mirror == b.mirror &&
         sameColor(a.color, b.color) && a.glow == b.glow && sameRect(a.bounds, b.bounds);
}

}  // namespace

bool sameFrame(const FrameState& a, const FrameState& b) {
  if (!sameEye(a.eyes[0], b.eyes[0]) || !sameEye(a.eyes[1], b.eyes[1])) return false;
  if (a.zzz <= 0.01f && b.zzz <= 0.01f) return true;  // Zzz invisible in both
  return a.zzz == b.zzz && a.zzzPhase == b.zzzPhase;
}

EyesScreen::EyesScreen(uint32_t seed)
    : rng_(seed), engine_(rng_), behavior_(engine_, gestures_, rng_) {}

void EyesScreen::restart(uint32_t now, bool withBoot) {
  behavior_.reset(now, withBoot);
  lastUpdateMs_ = now;
  hasLast_ = false;
  started_ = true;
}

void EyesScreen::onEnter(uint32_t now) {
  if (!started_) {
    restart(now, true);
    return;
  }
  // Back from another screen: continue without catching up on missed time.
  lastUpdateMs_ = now;
  hasLast_ = false;
  behavior_.noteInteraction(now);
}

void EyesScreen::handleTouch(const TouchSample& sample, uint32_t now) {
  lastTouch_ = sample;
  gestures_.update(sample, now);
  GestureEvent ev;
  while (gestures_.poll(ev)) {
    if (observer_) observer_(ev, observerCtx_);
    // A swipe left or right opens the dashboard, awake or asleep (asleep the
    // robot keeps sleeping behind it; only a double tap wakes it). Not during
    // the short sleep / wake transitions. A double tap is never a swipe.
    const SleepPhase sp = behavior_.sleepPhase();
    if (ev.type == GestureType::Swipe && (ev.dir == SwipeDir::Right || ev.dir == SwipeDir::Left) &&
        menuAvailable_ && (sp == SleepPhase::Awake || sp == SleepPhase::Sleeping) &&
        behavior_.state() != BehaviorState::Boot) {
      nav_ = ScreenId::Dashboard;
      navDir_ = ev.dir == SwipeDir::Right ? 1 : -1;
    }
    behavior_.handleGesture(ev, now);
  }
}

void EyesScreen::update(uint32_t now) {
  uint32_t dt = now - lastUpdateMs_;
  if (dt > cfg::kMaxUpdateStepMs) dt = cfg::kMaxUpdateStepMs;
  lastUpdateMs_ = now;
  behavior_.update(now);
  engine_.update(dt);
}

Rect EyesScreen::render(Canvas& canvas, bool forceFull) {
  FrameState fs = engine_.computeFrame();
  if (!forceFull && hasLast_ && sameFrame(fs, last_)) return Rect{};
  Rect region;
  if (forceFull || !hasLast_) {
    region = canvas.bounds();
  } else {
    region = Rect::unite(last_.eyes[0].bounds, last_.eyes[1].bounds);
    region = Rect::unite(region, fs.eyes[0].bounds);
    region = Rect::unite(region, fs.eyes[1].bounds);
    if (last_.zzz > 0.01f) region = Rect::unite(region, last_.zzzBounds);
    if (fs.zzz > 0.01f) region = Rect::unite(region, fs.zzzBounds);
    region = Rect::intersect(region, canvas.bounds());
  }
  renderer_.render(canvas, fs, region);
  last_ = fs;
  hasLast_ = true;
  return region;
}

bool EyesScreen::handleCommand(const Command& cmd, uint32_t now, IOutput& out) {
  char buf[96];
  switch (cmd.type) {
    case CommandType::Emotion:
      behavior_.commandEmotion(cmd.emotion, now);
      std::snprintf(buf, sizeof(buf), "OK emotion %s\n", emotionName(cmd.emotion));
      out.write(buf);
      if (behavior_.state() == BehaviorState::Sleeping)
        out.write("note: robot is asleep (sleep has priority) - use 'wake'\n");
      return true;
    case CommandType::Look:
      behavior_.commandLook(cmd.x, cmd.y, now);
      std::snprintf(buf, sizeof(buf), "OK look %.2f %.2f\n", cmd.x, cmd.y);
      out.write(buf);
      return true;
    case CommandType::Blink:
      behavior_.commandBlink(now);
      out.write("OK blink\n");
      return true;
    case CommandType::Sleep:
      behavior_.commandSleep(now);
      out.write("OK sleep\n");
      return true;
    case CommandType::Wake:
      behavior_.commandWake(now);
      out.write("OK wake\n");
      return true;
    case CommandType::Demo:
      behavior_.commandDemo(now);
      out.write("OK demo: neutral happy sad angry tired surprised love suspicious wink\n");
      return true;
    case CommandType::Anim: {
      IdleBehavior::Action a;
      if (!IdleBehavior::actionFromName(cmd.name, a)) {
        std::snprintf(buf, sizeof(buf), "anim: unknown animation '%.15s' - see 'help'\n", cmd.name);
        out.write(buf);
      } else if (!behavior_.commandAnim(a, now)) {
        out.write("anim: robot is asleep - double tap (or 'wake') first\n");
      } else {
        std::snprintf(buf, sizeof(buf), "OK anim %s\n", IdleBehavior::actionName(a));
        out.write(buf);
      }
      return true;
    }
    case CommandType::Reset:
      restart(now, false);
      out.write("OK reset\n");
      return true;
    default:
      return false;
  }
}

void EyesScreen::describe(ScreenDebugInfo& info) const {
  info.emotion = emotionName(engine_.emotion());
  info.state = behaviorStateName(behavior_.state());
  info.animation = behavior_.animationLabel();
  info.gaze = engine_.gaze();
  info.gazeTarget = engine_.gazeTarget();
  info.touchDown = gestures_.isPressed();
  Vec2 p = gestures_.isPressed() ? gestures_.position() : gestures_.rawPosition();
  info.touchX = static_cast<int>(p.x);
  info.touchY = static_cast<int>(p.y);
  info.hasFrame = hasLast_;
  if (hasLast_) info.frame = last_;
}

}  // namespace re
