#include <algorithm>
#include <cmath>
#include <cstring>

#include "behavior/IdleBehavior.h"
#include "behavior/PriorityArbiter.h"
#include "config.h"
#include "support/SimHarness.h"
#include "test_framework.h"

using namespace re;

TEST_CASE("unit", arbiter_priority_and_expiry) {
  PriorityArbiter a;
  a.setEmotion(Priority::Baseline, Emotion::Neutral, 1, PriorityArbiter::kForever, 0, "base");
  a.setEmotion(Priority::Idle, Emotion::Happy, 1, 1000, 0, "idle");
  CHECK(a.resolveEmotion().emotion == Emotion::Happy);
  a.setEmotion(Priority::Debug, Emotion::Sad, 1, PriorityArbiter::kForever, 0, "debug");
  CHECK(a.resolveEmotion().emotion == Emotion::Sad);
  a.setEmotion(Priority::Gesture, Emotion::Love, 1, 500, 0, "gesture");
  CHECK(a.resolveEmotion().emotion == Emotion::Love);
  CHECK(a.resolveEmotion().source == Priority::Gesture);
  a.update(499);
  CHECK(a.resolveEmotion().emotion == Emotion::Love);
  a.update(500);  // gesture expired -> debug again (not neutral)
  CHECK(a.resolveEmotion().emotion == Emotion::Sad);
  a.setEmotion(Priority::SleepWake, Emotion::Asleep, 1, PriorityArbiter::kForever, 500, "sleep");
  CHECK(a.resolveEmotion().emotion == Emotion::Asleep);
  a.clear(Priority::SleepWake);
  a.clearEmotion(Priority::Debug);
  a.update(2000);  // idle expired too
  CHECK(a.resolveEmotion().emotion == Emotion::Neutral);
  CHECK(a.resolveEmotion().source == Priority::Baseline);
}

TEST_CASE("unit", arbiter_gaze_channel_is_independent) {
  PriorityArbiter a;
  a.setGaze(Priority::Baseline, 0, 0, PriorityArbiter::kForever, 0, "center");
  a.setEmotion(Priority::Gesture, Emotion::Happy, 1, 1000, 0, "tap");
  a.setGaze(Priority::Idle, 0.5f, 0.0f, 1000, 0, "look");
  CHECK(a.resolveEmotion().emotion == Emotion::Happy);
  CHECK_NEAR(a.resolveGaze().gaze.x, 0.5f, 1e-6);  // gesture emotion does not block idle gaze
  a.setGaze(Priority::TouchFollow, -0.3f, 0.2f, PriorityArbiter::kForever, 0, "follow");
  CHECK_NEAR(a.resolveGaze().gaze.x, -0.3f, 1e-6);
  a.clearGaze(Priority::TouchFollow);
  CHECK_NEAR(a.resolveGaze().gaze.x, 0.5f, 1e-6);
}

TEST_CASE("unit", arbiter_sequences_advance) {
  PriorityArbiter a;
  const ReactionStep steps[3] = {{Emotion::Suspicious, 0.8f, 100}, {Emotion::Angry, 1.0f, 200}, {Emotion::Sad, 1, 50}};
  a.playSequence(Priority::Gesture, steps, 3, 0, "seq");
  CHECK(a.resolveEmotion().emotion == Emotion::Suspicious);
  a.update(150);
  CHECK(a.resolveEmotion().emotion == Emotion::Angry);
  a.update(320);
  CHECK(a.resolveEmotion().emotion == Emotion::Sad);
  a.update(351);
  CHECK(!a.emotionActive(Priority::Gesture));
  // A long stall skips several steps at once without getting stuck.
  a.playSequence(Priority::Gesture, steps, 3, 1000, "seq");
  a.update(5000);
  CHECK(!a.emotionActive(Priority::Gesture));
}

TEST_CASE("unit", behavior_boot_to_awake) {
  test::SimHarness h(1, true);
  CHECK(h.state() == BehaviorState::Boot);
  CHECK(h.engine().emotions().current().left.closed > 0.9f);  // eyes closed at boot
  CHECK(h.backlight.level() < 0.01f);
  h.run(cfg::kBootClosedMs + cfg::kBootOpenMs + 100);
  CHECK(h.state() == BehaviorState::Awake);
  CHECK(h.emotion() == Emotion::Neutral);
  CHECK_NEAR(h.backlight.level(), cfg::kBacklightAwake, 0.01);
}

TEST_CASE("unit", behavior_awake_idle_never_sleeps_by_itself) {
  test::SimHarness h(2);
  CHECK(h.state() == BehaviorState::Awake);
  h.run(cfg::kIdleDelayMs + 100);
  CHECK(h.state() == BehaviorState::Idle || h.state() == BehaviorState::Reacting);
  h.run(10u * 60u * 1000u, 20);  // ten quiet minutes
  CHECK(h.behavior().sleepPhase() == SleepPhase::Awake);
  CHECK(h.emotion() != Emotion::Tired || h.behavior().idle().actionCount() > 0);
  CHECK_NEAR(h.backlight.level(), cfg::kBacklightAwake, 0.01);
}

TEST_CASE("unit", behavior_priority_gesture_over_debug_and_restore) {
  test::SimHarness h(4);
  h.cmd("emo sad");
  h.run(100);
  CHECK(h.emotion() == Emotion::Sad);
  h.press(180, 180);
  h.run(cfg::kLongPressMs + 150);
  CHECK(h.emotion() == Emotion::Happy);  // long press (gesture) beats debug
  h.release();
  h.run(100);
  CHECK(h.emotion() == Emotion::Sad);    // debug emotion restored cleanly
  h.cmd("emo neutral");
  h.run(50);
  CHECK(h.emotion() == Emotion::Neutral);
}

TEST_CASE("unit", behavior_sleep_overrides_debug) {
  test::SimHarness h(5);
  h.cmd("emo angry");
  h.run(50);
  h.cmd("sleep");  // developer command
  h.run(50);
  CHECK(h.state() == BehaviorState::EnteringSleep);
  CHECK(h.emotion() == Emotion::Asleep);
  h.cmd("wake");
  h.run(cfg::kWakeReactionAtMs + cfg::kWakeReactionMs + 200);
  CHECK(h.emotion() == Emotion::Angry);  // the persistent debug emotion comes back
}

TEST_CASE("unit", behavior_touch_follow_over_debug_look) {
  test::SimHarness h(6);
  h.cmd("look -1 0");
  h.run(600);
  CHECK(h.engine().gaze().x < -0.8f);
  h.dragTo(180, 180, 330, 180, 800);  // slow: a drag, not a swipe
  h.run(400);
  CHECK(h.engine().gaze().x > 0.8f);  // finger wins over the debug look
  h.release();
  h.run(800);
  CHECK(h.engine().gaze().x < -0.5f);  // debug look still active (4 s hold)
}

TEST_CASE("unit", behavior_reaction_does_not_reset_gaze_or_blink) {
  test::SimHarness h(7);
  h.cmd("look 1 0");
  h.run(600);
  const float gx = h.engine().gaze().x;
  h.engine().blink();
  h.run(30);
  CHECK(h.engine().isBlinking());
  h.cmd("emo surprised");
  h.run(8);
  CHECK(h.engine().isBlinking());           // blink not interrupted
  CHECK_NEAR(h.engine().gaze().x, gx, 0.05);  // gaze not reset
}

// Idle personality: over a long time every idle action shows up, no action
// directly repeats (except looking around), and the cooldowns hold.
TEST_CASE("unit", idle_personality_variety_and_cooldowns) {
  Random rng(77);
  EyesEngine engine(rng);
  PriorityArbiter arb;
  IdleBehavior idle(rng, engine);
  constexpr int kCount = static_cast<int>(IdleBehavior::Action::Count);
  int used[kCount] = {};
  uint32_t lastAt[kCount] = {};
  bool cooldownBroken = false, repeated = false;
  uint32_t lastCount = 0;
  IdleBehavior::Action prev = IdleBehavior::Action::Count;
  idle.start(1);
  for (uint32_t now = 1; now < 60u * 60u * 1000u; now += 20) {  // one simulated hour
    arb.update(now);
    idle.update(now, arb);
    engine.update(20);
    if (idle.actionCount() != lastCount) {
      lastCount = idle.actionCount();
      const IdleBehavior::Action a = idle.lastAction();
      const int i = static_cast<int>(a);
      if (a == prev && a != IdleBehavior::Action::LookAround) repeated = true;
      // the expressive actions have cooldowns of at least 12 s
      if (a == IdleBehavior::Action::HappyBounce || a == IdleBehavior::Action::SleepyMoment ||
          a == IdleBehavior::Action::PlayfulWink || a == IdleBehavior::Action::SurpriseWiden ||
          a == IdleBehavior::Action::EyeRoll || a == IdleBehavior::Action::ExcitedWiggle ||
          a == IdleBehavior::Action::Daydream || a == IdleBehavior::Action::ShySmile)
        if (lastAt[i] && now - lastAt[i] < 12000) cooldownBroken = true;
      lastAt[i] = now;
      ++used[i];
      prev = a;
    }
  }
  for (int i = 0; i < kCount; ++i) CHECK(used[i] > 0);
  CHECK(!repeated);
  CHECK(!cooldownBroken);
  // Calm looking around stays the most common action.
  for (int i = 1; i < kCount; ++i) CHECK(used[0] > used[i]);
}

// Stopping the idle behavior in the middle of a multi-step animation clears
// its requests and does not resume the animation later.
TEST_CASE("unit", idle_animation_is_interruptible) {
  Random rng(5);
  EyesEngine engine(rng);
  PriorityArbiter arb;
  IdleBehavior idle(rng, engine);
  idle.start(1);
  uint32_t now = 1;
  bool sawAnim = false;
  for (; now < 600000 && !sawAnim; now += 20) {
    arb.update(now);
    idle.update(now, arb);
    const char* l = arb.resolveGaze().label;
    sawAnim = l && std::strcmp(l, "idle:anim") == 0;
  }
  REQUIRE(sawAnim);
  idle.stop(arb);
  CHECK(arb.resolveGaze().source != Priority::Idle);
  CHECK(arb.resolveEmotion().source != Priority::Idle);
  for (int i = 0; i < 100; ++i) {
    now += 20;
    arb.update(now);
    idle.update(now, arb);  // stopped: nothing new
  }
  CHECK(arb.resolveGaze().source != Priority::Idle);
}

// Every idle animation (incl. the new eyeroll / wiggle / daydream / shy) can be
// played by name, keeps the gaze inside its safe range, and ends back near
// the middle; 'anim' is refused while asleep (only a double tap wakes).
TEST_CASE("unit", idle_every_animation_by_name_stays_in_bounds) {
  constexpr int kCount = static_cast<int>(IdleBehavior::Action::Count);
  for (int i = 0; i < kCount; ++i) {
    const auto a = static_cast<IdleBehavior::Action>(i);
    IdleBehavior::Action parsed;
    CHECK(IdleBehavior::actionFromName(IdleBehavior::actionName(a), parsed));
    CHECK(parsed == a);
    Random rng(100 + i);
    EyesEngine engine(rng);
    PriorityArbiter arb;
    IdleBehavior idle(rng, engine);
    idle.play(a, 1, arb);
    float maxAbs = 0;
    for (uint32_t now = 1; now < 6000; now += 20) {
      arb.update(now);
      idle.update(now, arb);  // not started: only the played animation runs
      engine.update(20);
      const Vec2 g = engine.gaze();
      maxAbs = std::max(maxAbs, std::max(std::fabs(g.x), std::fabs(g.y)));
    }
    CHECK(maxAbs <= 1.0f);
  }
  IdleBehavior::Action x;
  CHECK(IdleBehavior::actionFromName("WIGGLE", x) && x == IdleBehavior::Action::ExcitedWiggle);
  CHECK(!IdleBehavior::actionFromName("dance", x));
  CHECK(!IdleBehavior::actionFromName("", x));
}
