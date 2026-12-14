// Complete interaction sequences through the real App (gesture recognizer ->
// behavior controller -> eyes engine -> renderer -> display), driven by a
// simulated touch panel and a manual clock.
#include <cstring>
#include <string>

#include "config.h"
#include "support/SimHarness.h"
#include "test_framework.h"

using namespace re;

namespace {

// Wait for the multi-tap window so a single tap is emitted.
constexpr uint32_t kTapSettle = cfg::kMultiTapGapMs + 60;

}  // namespace

TEST_CASE("integration", boot_to_neutral) {
  test::SimHarness h(21, true);
  CHECK(h.state() == BehaviorState::Boot);
  h.run(200);
  CHECK(h.engine().computeFrame().eyes[0].halfH < 10.0f);  // still closed
  h.run(cfg::kBootClosedMs + cfg::kBootOpenMs);
  CHECK(h.state() == BehaviorState::Awake);
  h.run(600);
  CHECK(h.emotion() == Emotion::Neutral);
  CHECK(h.engine().computeFrame().eyes[0].halfH > cfg::kEyeHeight * 0.45f);
  CHECK(h.display.presents > 10);
}

TEST_CASE("integration", neutral_blink_neutral) {
  test::SimHarness h(22);
  h.engine().setAutoBlink(false);
  h.run(500);
  const float open = h.engine().computeFrame().eyes[0].halfH;
  h.cmd("blink");
  float minH = open;
  for (int i = 0; i < 40; ++i) {
    h.run(8);
    float hh = h.engine().computeFrame().eyes[0].halfH;
    if (hh < minH) minH = hh;
  }
  CHECK(minH < 4.0f);
  h.run(300);
  CHECK_NEAR(h.engine().computeFrame().eyes[0].halfH, open, 1.5);
  CHECK(h.emotion() == Emotion::Neutral);
}

TEST_CASE("integration", neutral_happy_neutral) {
  test::SimHarness h(23);
  h.cmd("emo happy");
  h.run(600);
  CHECK(h.emotion() == Emotion::Happy);
  CHECK(h.engine().emotions().current().left.happy > 0.99f);
  h.cmd("emo neutral");
  h.run(600);
  CHECK(h.emotion() == Emotion::Neutral);
  CHECK(h.engine().emotions().current().left.happy < 0.01f);
}

TEST_CASE("integration", touch_tap_reaction_and_return) {
  test::SimHarness h(24);
  h.run(200);
  h.tap();
  h.run(kTapSettle);
  const Emotion e = h.emotion();
  CHECK_MSG(e == Emotion::Happy || e == Emotion::Surprised, "got %s", emotionName(e));
  CHECK(h.state() == BehaviorState::Reacting);
  h.run(cfg::kTapReactionMs + 200);
  CHECK(h.emotion() == Emotion::Neutral);
  CHECK(h.state() == BehaviorState::Awake);
}

TEST_CASE("integration", tap_reactions_are_randomized) {
  bool sawHappy = false, sawSurprised = false;
  for (uint32_t seed = 1; seed <= 12; ++seed) {
    test::SimHarness h(seed);
    h.tap();
    h.run(kTapSettle);
    sawHappy |= h.emotion() == Emotion::Happy;
    sawSurprised |= h.emotion() == Emotion::Surprised;
  }
  CHECK(sawHappy && sawSurprised);
}

TEST_CASE("integration", double_tap_love_or_wink) {
  bool sawLove = false, sawWink = false;
  for (uint32_t seed = 1; seed <= 12; ++seed) {
    test::SimHarness h(seed * 7);
    h.tap(170, 170, 70);
    h.run(110);
    h.tap(172, 171, 70);
    h.run(kTapSettle);
    const Emotion e = h.emotion();
    CHECK_MSG(e == Emotion::Love || e == Emotion::Wink, "got %s", emotionName(e));
    sawLove |= e == Emotion::Love;
    sawWink |= e == Emotion::Wink;
    h.run(cfg::kDoubleTapReactionMs + 300);
    CHECK(h.emotion() == Emotion::Neutral);
  }
  CHECK(sawLove && sawWink);
}

TEST_CASE("integration", long_press_happy_while_held) {
  test::SimHarness h(25);
  h.press(180, 180);
  h.run(cfg::kLongPressMs + 100);
  CHECK(h.emotion() == Emotion::Happy);
  h.run(3000);  // stays happy while held
  CHECK(h.emotion() == Emotion::Happy);
  h.release();
  h.run(100);
  CHECK(h.emotion() == Emotion::Neutral);
}

TEST_CASE("integration", touch_movement_gaze_follows) {
  test::SimHarness h(26);
  h.engine().setMicroMovements(false);
  h.dragTo(180, 180, 320, 180, 900);
  h.run(300);
  CHECK(h.engine().gaze().x > 0.8f);
  CHECK(std::fabs(h.engine().gaze().y) < 0.2f);
  // Follow the finger up-left without sudden jumps.
  float prevX = h.engine().gaze().x;
  float maxStep = 0.0f;
  for (int i = 1; i <= 100; ++i) {
    h.move(320 - i * 2, 180 - i);
    h.run(8);
    float gx = h.engine().gaze().x;
    if (std::fabs(gx - prevX) > maxStep) maxStep = std::fabs(gx - prevX);
    prevX = gx;
  }
  h.run(300);
  CHECK(h.engine().gaze().y < -0.5f);
  CHECK(maxStep < 0.15f);
  h.release();
  h.run(900);
  CHECK(std::fabs(h.engine().gazeTarget().x) < 0.05f);  // back to center
  CHECK(std::fabs(h.engine().gaze().x) < 0.1f);
}

TEST_CASE("integration", swipe_looks_in_direction) {
  // Vertical swipes stay on the eyes (left/right open the dashboard).
  test::SimHarness h(27);
  h.dragTo(180, 260, 180, 120, 160);
  h.release();
  h.run(200);
  CHECK(h.engine().gazeTarget().y < -0.9f);
  h.run(cfg::kSwipeLookMs + 400);
  CHECK(std::fabs(h.engine().gazeTarget().y) < 0.1f);
}

TEST_CASE("integration", idle_to_sleep) {
  test::SimHarness h(28);
  h.run(cfg::kIdleDelayMs + 200);
  CHECK(h.state() == BehaviorState::Idle || h.state() == BehaviorState::Reacting);
  // Idle behavior actually does something.
  h.run(20000);
  CHECK(h.behavior().idle().actionCount() >= 3);
  h.run(cfg::kSleepTimeoutMs);
  CHECK(h.state() == BehaviorState::Sleeping);
  h.run(cfg::kFallAsleepCloseMs + cfg::kBacklightDimMs + 500);
  CHECK(h.engine().computeFrame().eyes[0].halfH < 4.0f);
  CHECK_NEAR(h.backlight.level(), cfg::kBacklightSleep, 0.01);
  CHECK(h.engine().zzzLevel() > 0.9f);
  // Reduced frame rate while asleep.
  const uint32_t before = h.display.presents;
  h.run(2000);
  const uint32_t frames = h.display.presents - before;
  CHECK_MSG(frames <= 2 * cfg::kSleepFps + 2, "%u frames in 2 s", frames);
  CHECK(frames >= 2);  // Zzz still animates
}

TEST_CASE("integration", sleep_wake_neutral) {
  test::SimHarness h(29);
  h.cmd("sleep");
  h.run(cfg::kFallAsleepCloseMs + cfg::kBacklightDimMs + 500);
  REQUIRE(h.state() == BehaviorState::Sleeping);
  h.press(180, 180);
  h.run(40);
  CHECK(h.state() == BehaviorState::Waking);
  h.run(120);
  h.release();
  // Duplicate touches during waking are ignored.
  h.run(200);
  h.tap();
  h.tap();
  CHECK(h.state() == BehaviorState::Waking);
  h.run(cfg::kBacklightRestoreMs);
  CHECK(h.backlight.level() > cfg::kBacklightAwake * 0.9f);
  h.run(cfg::kWakeReactionAtMs);
  CHECK(h.state() == BehaviorState::Reacting || h.state() == BehaviorState::Awake);
  CHECK(h.emotion() == Emotion::Happy || h.emotion() == Emotion::Surprised);
  h.run(cfg::kWakeReactionMs + 400);
  CHECK(h.emotion() == Emotion::Neutral);
  CHECK(h.state() == BehaviorState::Awake);
  CHECK(h.engine().zzzLevel() < 0.05f);
  CHECK(h.engine().computeFrame().eyes[0].halfH > cfg::kEyeHeight * 0.45f);
}

TEST_CASE("integration", drowsy_touch_wakes_immediately) {
  test::SimHarness h(30);
  h.run(cfg::kSleepTimeoutMs - cfg::kDrowsyDurationMs + 500);
  REQUIRE(h.state() == BehaviorState::Drowsy);
  h.tap();
  h.run(50);
  CHECK(h.state() == BehaviorState::Reacting);
  h.run(kTapSettle + 50);
  CHECK(h.emotion() != Emotion::Tired);
}

TEST_CASE("integration", rapid_taps_angry) {
  test::SimHarness h(31);
  h.run(100);
  for (int i = 0; i < 5; ++i) {
    h.tap(180, 180, 60);
    h.run(100);
  }
  h.run(cfg::kAnnoyedMs + 100);
  CHECK(h.emotion() == Emotion::Angry);
  h.run(cfg::kAngryMs + 600);
  CHECK(h.emotion() == Emotion::Neutral);
}

TEST_CASE("integration", demo_runs_all_emotions) {
  test::SimHarness h(32);
  h.cmd("demo");
  bool seen[kEmotionCount] = {};
  int t = 0;
  for (; t < 30000 && h.behavior().isDemoRunning(); t += 50) {
    h.run(50);
    seen[static_cast<int>(h.emotion())] = true;
  }
  for (int i = 0; i < kPublicEmotionCount; ++i) CHECK_MSG(seen[i], "demo missed %s", emotionName(static_cast<Emotion>(i)));
  CHECK(!h.behavior().isDemoRunning());
  CHECK_MSG(t > 15000 && t < 20000, "demo took %d ms", t);
  h.run(400);
  CHECK(h.emotion() == Emotion::Neutral);
}

TEST_CASE("integration", partial_redraw_and_full_overlay) {
  test::SimHarness h(33);
  h.run(500);
  // Normal frames only redraw the eye area, not the whole screen.
  const re::Rect r = h.display.lastRegion;
  CHECK(!r.empty());
  CHECK(r.width() * r.height() < cfg::kDisplayWidth * cfg::kDisplayHeight * 0.7);
  h.cmd("overlay debug");
  h.run(100);
  CHECK(h.display.lastRegion.width() == cfg::kDisplayWidth);
  h.cmd("overlay off");
  h.run(100);
  CHECK(h.display.lastRegion.width() * h.display.lastRegion.height() <
        cfg::kDisplayWidth * cfg::kDisplayHeight * 0.7);
}
