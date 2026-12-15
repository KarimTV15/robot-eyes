#include "BehaviorController.h"

#include <cmath>

#include "config.h"

namespace re {

namespace {

float absf(float v) { return v < 0.0f ? -v : v; }

}  // namespace

BehaviorController::BehaviorController(EyesEngine& engine, GestureRecognizer& gestures, Random& rng)
    : engine_(engine), gestures_(gestures), rng_(rng), idle_(rng, engine) {}

void BehaviorController::reset(uint32_t now, bool withBoot) {
  idle_.stop(arb_);
  arb_.clearAll();
  arb_.setEmotion(Priority::Baseline, Emotion::Neutral, 1.0f, PriorityArbiter::kForever, now,
                  "neutral");
  arb_.setGaze(Priority::Baseline, 0.0f, 0.0f, PriorityArbiter::kForever, now, "center");
  gestures_.reset();
  engine_.setAutoBlink(true);
  engine_.setMicroMovements(true);
  engine_.setZzz(false);
  engine_.setSleepBreathing(false);
  demo_ = false;
  lastInteractionMs_ = now;
  lastUpdateMs_ = now;
  bootOpened_ = false;
  wakeStage_ = 0;
  sleepCount_ = 0;
  wakeCount_ = 0;
  if (withBoot) {
    engine_.reset(Emotion::Asleep);
    arb_.setEmotion(Priority::SleepWake, Emotion::Asleep, 1.0f, PriorityArbiter::kForever, now,
                    "boot");
    backlight_ = 0.0f;
    backlightTarget_ = 0.0f;
    state_ = BehaviorState::Boot;
    stateStartMs_ = now;
  } else {
    engine_.reset(Emotion::Neutral);
    backlight_ = cfg::kBacklightAwake;
    backlightTarget_ = cfg::kBacklightAwake;
    state_ = BehaviorState::Awake;
    stateStartMs_ = now;
  }
  applyToEngine();
}

void BehaviorController::enter(BehaviorState s, uint32_t now) {
  state_ = s;
  stateStartMs_ = now;
  switch (s) {
    case BehaviorState::Boot:
    case BehaviorState::Awake:
    case BehaviorState::Reacting:
      idle_.stop(arb_);
      break;
    case BehaviorState::Idle:
      break;
    case BehaviorState::EnteringSleep:
      // Interrupt whatever is playing, then close the eyes slowly.
      idle_.stop(arb_);
      arb_.clear(Priority::Gesture);
      arb_.clear(Priority::Reaction);
      arb_.clear(Priority::TouchFollow);
      if (demo_) {
        arb_.clear(Priority::Debug);
        demo_ = false;
      }
      arb_.setEmotion(Priority::SleepWake, Emotion::Asleep, 1.0f, PriorityArbiter::kForever, now,
                      "sleep:close");
      arb_.setGaze(Priority::SleepWake, 0.0f, 0.2f, PriorityArbiter::kForever, now, "sleep", 0.8f);
      engine_.setAutoBlink(false);
      engine_.setMicroMovements(false);
      break;
    case BehaviorState::Sleeping:
      // Display stays on: breathing eyes and Zzz (SLEEP_MODE.md).
      engine_.setZzz(true);
      engine_.setSleepBreathing(true);
      backlightTarget_ = cfg::kBacklightSleep;
      backlightRatePerMs_ = absf(backlight_ - backlightTarget_) / static_cast<float>(cfg::kBacklightDimMs);
      break;
    case BehaviorState::Waking:
      wakeStage_ = 0;
      engine_.setZzz(false);
      engine_.setSleepBreathing(false);
      engine_.setAutoBlink(true);
      engine_.setMicroMovements(true);
      backlightTarget_ = cfg::kBacklightAwake;
      backlightRatePerMs_ =
          absf(backlightTarget_ - backlight_) / static_cast<float>(cfg::kBacklightRestoreMs);
      arb_.setEmotion(Priority::SleepWake, Emotion::Tired, 1.0f, PriorityArbiter::kForever, now,
                      "wake:open", static_cast<int>(cfg::kWakeOpenMs * 6 / 10));
      arb_.setGaze(Priority::SleepWake, 0.0f, 0.0f, PriorityArbiter::kForever, now, "wake", 0.3f);
      break;
  }
}

SleepPhase BehaviorController::sleepPhase() const {
  switch (state_) {
    case BehaviorState::EnteringSleep: return SleepPhase::EnteringSleep;
    case BehaviorState::Sleeping: return SleepPhase::Sleeping;
    case BehaviorState::Waking: return SleepPhase::Waking;
    default: return SleepPhase::Awake;
  }
}

void BehaviorController::goToSleep(uint32_t now) {
  if (!awakeFamily()) return;
  ++sleepCount_;
  enter(BehaviorState::EnteringSleep, now);
}

void BehaviorController::wakeUp(uint32_t now) {
  if (state_ != BehaviorState::Sleeping && state_ != BehaviorState::EnteringSleep) return;
  ++wakeCount_;
  lastInteractionMs_ = now;
  enter(BehaviorState::Waking, now);
}

void BehaviorController::handleGesture(const GestureEvent& ev, uint32_t now) {
  // The sleep double tap: exactly two deliberate taps (the recognizer has
  // already rejected long presses, moved touches, bounces and wide gaps; a
  // third tap makes it a triple tap, which never toggles sleep).
  const bool sleepDoubleTap = ev.type == GestureType::DoubleTap && ev.count == 2;
  switch (state_) {
    case BehaviorState::EnteringSleep:
    case BehaviorState::Sleeping:
      // Asleep, only the wake double tap counts. Single taps, presses and
      // swipes never wake the robot.
      if (sleepDoubleTap) wakeUp(now);
      return;
    case BehaviorState::Waking:
    case BehaviorState::Boot:
      // Touches during a transition are ignored (no double toggles).
      if (ev.type == GestureType::TouchDown) gestures_.suppressUntilRelease();
      return;
    default:
      break;
  }
  if (ev.type == GestureType::TouchDown) {
    lastInteractionMs_ = now;
    if (state_ == BehaviorState::Idle) enter(BehaviorState::Awake, now);
    return;
  }
  if (!awakeFamily()) return;
  lastInteractionMs_ = now;

  switch (ev.type) {
    case GestureType::Tap: {
      // Mostly alternate, so repeated taps do not show the same face.
      const bool happy = lastTapHappy_ ? rng_.chance(0.3f) : rng_.chance(0.7f);
      lastTapHappy_ = happy;
      const Emotion e = happy ? Emotion::Happy : Emotion::Surprised;
      arb_.setEmotion(Priority::Gesture, e, 1.0f, cfg::kTapReactionMs, now, happy ? "tap:happy" : "tap:surprised");
      // Glance toward the touched spot.
      float gx = (ev.x - cfg::kDisplayCenterX) / cfg::kFollowRangePx;
      float gy = (ev.y - cfg::kDisplayCenterY) / cfg::kFollowRangePx;
      const float len = std::sqrt(gx * gx + gy * gy);
      if (len > 1.0f) {
        gx /= len;
        gy /= len;
      }
      if constexpr (cfg::kTapLookStrength > 0.0f)
        arb_.setGaze(Priority::Gesture, gx * cfg::kTapLookStrength, gy * cfg::kTapLookStrength, cfg::kTapLookMs, now,
                     "tap:look", 0.06f);
      break;
    }
    case GestureType::DoubleTap: {
      if (sleepDoubleTap) {
        goToSleep(now);
        break;
      }
      // Triple tap: the playful wink / love reaction.
      if (rng_.chance(0.5f)) {
        arb_.setEmotion(Priority::Gesture, Emotion::Wink, 1.0f, cfg::kWinkReactionMs, now,
                        "doubletap:wink");
      } else {
        arb_.setEmotion(Priority::Gesture, Emotion::Love, 1.0f, cfg::kDoubleTapReactionMs, now,
                        "doubletap:love");
      }
      break;
    }
    case GestureType::LongPressStart:
      arb_.setEmotion(Priority::Gesture, Emotion::Happy, 1.0f, PriorityArbiter::kForever, now,
                      "longpress:happy");
      break;
    case GestureType::LongPressEnd:
      arb_.clearEmotion(Priority::Gesture);
      break;
    case GestureType::DragEnd:
      arb_.clearGaze(Priority::TouchFollow);
      break;
    case GestureType::Swipe: {
      float gx = 0.0f, gy = 0.0f;
      switch (ev.dir) {
        case SwipeDir::Left: gx = -1.0f; break;
        case SwipeDir::Right: gx = 1.0f; break;
        case SwipeDir::Up: gy = -1.0f; break;
        case SwipeDir::Down: gy = 1.0f; break;
        case SwipeDir::None: break;
      }
      arb_.setGaze(Priority::Gesture, gx, gy, cfg::kSwipeLookMs, now, "swipe:look", 0.07f);
      break;
    }
    case GestureType::RapidTaps: {
      const ReactionStep steps[2] = {{Emotion::Suspicious, 0.8f, cfg::kAnnoyedMs},
                                     {Emotion::Angry, 1.0f, cfg::kAngryMs}};
      arb_.playSequence(Priority::Gesture, steps, 2, now, "rapidtaps:angry");
      break;
    }
    default: break;
  }
}

void BehaviorController::update(uint32_t now) {
  const uint32_t dt = now - lastUpdateMs_;
  lastUpdateMs_ = now;
  arb_.update(now);
  if (demo_ && !arb_.sequenceRunning(Priority::Debug)) demo_ = false;

  // Touch following (priority 2).
  if (awakeFamily() && gestures_.isFollowing()) {
    Vec2 p = gestures_.position();
    float gx = (p.x - cfg::kDisplayCenterX) / cfg::kFollowRangePx;
    float gy = (p.y - cfg::kDisplayCenterY) / cfg::kFollowRangePx;
    float len = std::sqrt(gx * gx + gy * gy);
    if (len > 1.0f) {
      gx /= len;
      gy /= len;
    }
    arb_.setGaze(Priority::TouchFollow, gx, gy, PriorityArbiter::kForever, now, "touch:follow",
                 cfg::kTouchFollowSmoothTime);
  } else {
    arb_.clearGaze(Priority::TouchFollow);
  }
  if (awakeFamily() && gestures_.isPressed()) lastInteractionMs_ = now;

  const uint32_t inState = now - stateStartMs_;
  const uint32_t inactive = now - lastInteractionMs_;

  switch (state_) {
    case BehaviorState::Boot:
      if (!bootOpened_ && inState >= cfg::kBootClosedMs) {
        bootOpened_ = true;
        arb_.setEmotion(Priority::SleepWake, Emotion::Neutral, 1.0f, PriorityArbiter::kForever,
                        now, "boot:open", static_cast<int>(cfg::kBootOpenMs));
        backlightTarget_ = cfg::kBacklightAwake;
        backlightRatePerMs_ = cfg::kBacklightAwake / static_cast<float>(cfg::kBacklightRestoreMs);
      }
      if (inState >= cfg::kBootClosedMs + cfg::kBootOpenMs) {
        arb_.clear(Priority::SleepWake);
        engine_.blink();
        lastInteractionMs_ = now;
        enter(BehaviorState::Awake, now);
      }
      break;

    case BehaviorState::Awake:
    case BehaviorState::Idle:
    case BehaviorState::Reacting: {
      // No inactivity timeout here, ever: sleep is double-tap only.
      const bool reacting = arb_.emotionActive(Priority::Gesture) ||
                            arb_.emotionActive(Priority::Reaction) ||
                            arb_.gazeActive(Priority::Gesture);
      BehaviorState desired = reacting ? BehaviorState::Reacting
                                       : (inactive >= cfg::kIdleDelayMs ? BehaviorState::Idle
                                                                        : BehaviorState::Awake);
      if (desired != state_) enter(desired, now);
      if (state_ == BehaviorState::Idle && !isDemoRunning()) {
        idle_.start(now);
        idle_.update(now, arb_);
      } else {
        idle_.stop(arb_);
      }
      break;
    }

    case BehaviorState::EnteringSleep:
      if (inState >= cfg::kFallAsleepCloseMs) enter(BehaviorState::Sleeping, now);
      break;

    case BehaviorState::Sleeping:
      break;

    case BehaviorState::Waking:
      if (wakeStage_ == 0 && inState >= cfg::kWakeOpenMs * 55 / 100) {
        arb_.setEmotion(Priority::SleepWake, Emotion::Neutral, 1.0f, PriorityArbiter::kForever,
                        now, "wake:open", static_cast<int>(cfg::kWakeOpenMs / 2));
        wakeStage_ = 1;
      }
      if (wakeStage_ == 1 && inState >= cfg::kWakeBlinkAtMs) {
        engine_.blink();
        wakeStage_ = 2;
      }
      if (wakeStage_ == 2 && inState >= cfg::kWakeReactionAtMs) {
        arb_.clear(Priority::SleepWake);
        Emotion e = rng_.chance(0.5f) ? Emotion::Happy : Emotion::Surprised;
        arb_.setEmotion(Priority::Reaction, e, 1.0f, cfg::kWakeReactionMs, now, "wake:greet");
        lastInteractionMs_ = now;
        wakeStage_ = 3;
        enter(BehaviorState::Reacting, now);
      }
      break;
  }

  applyToEngine();
  updateBacklight(dt);
}

void BehaviorController::updateBacklight(uint32_t dtMs) {
  const float step = backlightRatePerMs_ * static_cast<float>(dtMs);
  if (backlight_ < backlightTarget_) {
    backlight_ += step;
    if (backlight_ > backlightTarget_) backlight_ = backlightTarget_;
  } else if (backlight_ > backlightTarget_) {
    backlight_ -= step;
    if (backlight_ < backlightTarget_) backlight_ = backlightTarget_;
  }
}

void BehaviorController::applyToEngine() {
  PriorityArbiter::EmotionResult e = arb_.resolveEmotion();
  engine_.setEmotion(e.emotion, e.intensity, e.transitionMs);
  emotionLabel_ = e.label;
  PriorityArbiter::GazeResult g = arb_.resolveGaze();
  engine_.setGazeTarget(g.gaze.x, g.gaze.y);
  engine_.setGazeSmoothTime(g.smoothTime > 0.0f ? g.smoothTime : cfg::kGazeSmoothTime);
  gazeLabel_ = g.label;
  emotionFromHigh_ = e.source != Priority::Baseline;
  gazeFromHigh_ = g.source != Priority::Baseline;
}

bool BehaviorController::wantsLowFrameRate() const {
  return state_ == BehaviorState::Sleeping && backlight_ == backlightTarget_;
}

const char* BehaviorController::animationLabel() const {
  if (engine_.isBlinking()) return "blink";
  if (emotionFromHigh_) return emotionLabel_;
  if (gazeFromHigh_) return gazeLabel_;
  if (engine_.emotions().isTransitioning()) return "transition";
  return "none";
}

void BehaviorController::commandEmotion(Emotion e, uint32_t now) {
  lastInteractionMs_ = now;
  demo_ = false;
  if (e == Emotion::Neutral) {
    arb_.clearEmotion(Priority::Debug);
  } else {
    arb_.setEmotion(Priority::Debug, e, 1.0f, cfg::kDebugEmotionHoldMs, now, "debug:emotion");
  }
  applyToEngine();
}

void BehaviorController::commandLook(float gx, float gy, uint32_t now) {
  lastInteractionMs_ = now;
  if (gx < -1.0f) gx = -1.0f;
  if (gx > 1.0f) gx = 1.0f;
  if (gy < -1.0f) gy = -1.0f;
  if (gy > 1.0f) gy = 1.0f;
  arb_.setGaze(Priority::Debug, gx, gy, cfg::kDebugLookHoldMs, now, "debug:look");
  applyToEngine();
}

void BehaviorController::commandBlink(uint32_t now) {
  lastInteractionMs_ = now;
  engine_.blink();
}

// Developer commands (console / emulator keys), never called automatically.
void BehaviorController::commandSleep(uint32_t now) {
  goToSleep(now);
  applyToEngine();
}

void BehaviorController::commandWake(uint32_t now) {
  wakeUp(now);
  applyToEngine();
}

bool BehaviorController::commandAnim(IdleBehavior::Action a, uint32_t now) {
  if (!awakeFamily()) return false;  // sleep has priority; only a double tap wakes
  lastInteractionMs_ = now;
  idle_.play(a, now, arb_);
  return true;
}

void BehaviorController::drinkReminderStart(uint32_t now) {
  if (!awakeFamily()) return;
  // Short surprise, then a happy look down at the glass while it fills.
  const ReactionStep steps[2] = {{Emotion::Surprised, 0.75f, cfg::kDrinkAppearMs},
                                 {Emotion::Happy, 0.55f, cfg::kDrinkFillMs}};
  arb_.playSequence(Priority::Reaction, steps, 2, now, "drink:notice");
  arb_.setGaze(Priority::Reaction, 0.0f, 0.3f, cfg::kDrinkAppearMs + cfg::kDrinkFillMs, now, "drink:watch", 0.2f);
  idle_.stop(arb_);
  applyToEngine();
}

void BehaviorController::drinkCelebrate(uint32_t now) {
  if (!awakeFamily()) return;
  lastInteractionMs_ = now;
  // Happy while sipping, then a short heart-eyed "thank you".
  const ReactionStep steps[2] = {{Emotion::Happy, 1.0f, cfg::kDrinkSipMs},
                                 {Emotion::Love, 1.0f, 1300}};
  arb_.playSequence(Priority::Gesture, steps, 2, now, "drink:sip");
  arb_.setGaze(Priority::Gesture, 0.0f, 0.35f, cfg::kDrinkSipMs, now, "drink:sip", 0.18f);
  applyToEngine();
}

void BehaviorController::commandDemo(uint32_t now) {
  if (state_ == BehaviorState::Sleeping || state_ == BehaviorState::EnteringSleep) commandWake(now);
  lastInteractionMs_ = now;
  ReactionStep steps[kPublicEmotionCount + 1];
  int n = 0;
  for (int i = 0; i < kPublicEmotionCount; ++i) {
    Emotion e = static_cast<Emotion>(i);
    uint32_t d = (e == Emotion::Wink) ? cfg::kDemoStepMs * 2 / 3 : cfg::kDemoStepMs;
    steps[n++] = ReactionStep{e, 1.0f, d};
  }
  steps[n++] = ReactionStep{Emotion::Neutral, 1.0f, cfg::kDemoStepMs / 2};
  arb_.playSequence(Priority::Debug, steps, n, now, "demo");
  demo_ = true;
  applyToEngine();
}

}  // namespace re
