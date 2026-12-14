// Sleep mode is manual only (SLEEP_MODE.md): a deliberate double tap puts the
// robot to sleep, a second one wakes it, and nothing else - no inactivity, no
// missing music, no Bluetooth event - changes the sleep state. The display
// stays on and keeps animating; BLE and synchronization keep running.
#include <cstdint>

#include "config.h"
#include "support/SimHarness.h"
#include "support/TodoHarness.h"
#include "test_framework.h"

using namespace re;

namespace {

bool asleep(const BehaviorController& b) {
  return b.sleepPhase() == SleepPhase::EnteringSleep || b.sleepPhase() == SleepPhase::Sleeping;
}

// Lit eye pixels in the framebuffer (anything clearly blue).
int litPixels(const std::vector<uint16_t>& fb) {
  int n = 0;
  for (uint16_t p : fb)
    if ((p & 0x1F) > 8) ++n;
  return n;
}

}  // namespace

TEST_CASE("integration", sleep_single_tap_never_sleeps) {
  test::SimHarness h(101);
  for (int i = 0; i < 6; ++i) {
    h.tap(180, 180, 80);
    h.run(cfg::kMultiTapGapMs + 600);
    CHECK(h.behavior().sleepPhase() == SleepPhase::Awake);
  }
  CHECK(h.behavior().sleepCount() == 0);
}

TEST_CASE("integration", sleep_double_tap_enters_sleep_display_stays_on) {
  test::SimHarness h(102);
  h.run(500);
  h.doubleTap();
  CHECK(h.behavior().sleepPhase() == SleepPhase::EnteringSleep);
  CHECK(h.behavior().sleepCount() == 1);
  h.run(cfg::kFallAsleepCloseMs + 50);
  CHECK(h.behavior().sleepPhase() == SleepPhase::Sleeping);
  CHECK(h.emotion() == Emotion::Asleep);
  h.run(cfg::kBacklightDimMs + 500);
  // Display on: backlight never below the sleep minimum, eyes still drawn,
  // frames still presented (breathing + Zzz).
  CHECK(h.backlight.level() >= cfg::kBacklightSleepMin);
  CHECK_NEAR(h.backlight.level(), cfg::kBacklightSleep, 0.01);
  CHECK(litPixels(h.fb) > 200);
  CHECK(h.engine().zzzLevel() > 0.9f);
  CHECK(h.engine().sleepBreathLevel() > 0.9f);
  const uint32_t before = h.display.presents;
  float minH = 1e9f, maxH = 0.0f;
  for (int i = 0; i < 60; ++i) {
    h.run(100);
    const float hh = h.engine().computeFrame().eyes[0].halfH;
    if (hh < minH) minH = hh;
    if (hh > maxH) maxH = hh;
  }
  const uint32_t frames = h.display.presents - before;
  CHECK_MSG(frames >= 6 * cfg::kSleepFps / 2, "only %u frames in 6 s asleep", frames);
  CHECK_MSG(frames <= 6 * cfg::kSleepFps + 4, "%u frames in 6 s asleep (low rate expected)", frames);
  CHECK_MSG(maxH - minH > 0.5f, "closed eyes do not breathe (%.2f..%.2f)", minH, maxH);
}

TEST_CASE("integration", sleep_second_double_tap_wakes_nothing_else_does) {
  test::SimHarness h(103);
  h.doubleTap();
  h.run(cfg::kFallAsleepCloseMs + 300);
  REQUIRE(h.behavior().sleepPhase() == SleepPhase::Sleeping);
  // Single taps, a long press and a drag do not wake the robot.
  h.tap();
  h.run(cfg::kMultiTapGapMs + 300);
  h.press(150, 200);
  h.run(cfg::kLongPressMs + 400);
  h.release();
  h.run(500);
  h.dragTo(170, 150, 185, 215, 1500);  // slow drag, not a swipe
  h.release();
  h.run(600);
  REQUIRE(h.app->activeScreen() == ScreenId::Eyes);
  CHECK(h.behavior().sleepPhase() == SleepPhase::Sleeping);
  CHECK(h.behavior().wakeCount() == 0);
  // The second double tap wakes it.
  h.doubleTap();
  CHECK(h.behavior().sleepPhase() == SleepPhase::Waking);
  CHECK(h.behavior().wakeCount() == 1);
  // Touches while waking are ignored (no double toggle).
  h.doubleTap();
  CHECK(h.behavior().sleepCount() == 1);
  h.run(cfg::kWakeReactionAtMs + cfg::kWakeReactionMs + 500);
  CHECK(h.behavior().sleepPhase() == SleepPhase::Awake);
  CHECK(h.emotion() == Emotion::Neutral);
  CHECK(h.engine().zzzLevel() < 0.05f);
  CHECK(h.engine().sleepBreathLevel() < 0.05f);
  CHECK(h.engine().computeFrame().eyes[0].halfH > cfg::kEyeHeight * 0.45f);
}

TEST_CASE("integration", sleep_double_tap_during_closing_wakes) {
  test::SimHarness h(104);
  h.doubleTap();
  REQUIRE(h.behavior().sleepPhase() == SleepPhase::EnteringSleep);
  h.doubleTap();
  CHECK(h.behavior().sleepPhase() == SleepPhase::Waking);
}

TEST_CASE("integration", sleep_long_press_and_slow_taps_do_not_sleep) {
  test::SimHarness h(105);
  // A long press is not a tap.
  h.press(180, 180);
  h.run(cfg::kLongPressMs + 300);
  h.release();
  h.run(cfg::kMultiTapGapMs + 200);
  // Two long-ish touches (over the tap limit) in quick succession.
  h.tap(180, 180, cfg::kTapMaxMs + 60);
  h.run(100);
  h.tap(180, 180, cfg::kTapMaxMs + 60);
  h.run(cfg::kMultiTapGapMs + 200);
  // Two taps further apart than the double-tap gap.
  h.tap();
  h.run(cfg::kMultiTapGapMs + 150);
  h.tap();
  h.run(cfg::kMultiTapGapMs + 200);
  // Two taps far apart on the screen.
  h.tap(110, 180);
  h.run(120);
  h.tap(250, 180);
  h.run(cfg::kMultiTapGapMs + 200);
  CHECK(h.behavior().sleepPhase() == SleepPhase::Awake);
  CHECK(h.behavior().sleepCount() == 0);
}

TEST_CASE("integration", sleep_triple_and_rapid_taps_do_not_toggle) {
  test::SimHarness h(106);
  for (int i = 0; i < 3; ++i) {
    h.tap(180, 180, 60);
    h.run(120);
  }
  h.run(cfg::kMultiTapGapMs + 200);
  CHECK(h.behavior().sleepPhase() == SleepPhase::Awake);
  for (int i = 0; i < 6; ++i) {
    h.tap(180, 180, 60);
    h.run(100);
  }
  h.run(cfg::kMultiTapGapMs + 200);
  CHECK(h.behavior().sleepPhase() == SleepPhase::Awake);
  CHECK(h.behavior().sleepCount() == 0);
}

TEST_CASE("integration", sleep_inactivity_never_sleeps) {
  test::SimHarness h(107);
  // Three simulated hours without any input.
  for (int hour = 0; hour < 3; ++hour) {
    h.run(3600u * 1000u, 25);
    CHECK_MSG(h.behavior().sleepPhase() == SleepPhase::Awake, "asleep after %d h", hour + 1);
  }
  CHECK(h.behavior().sleepCount() == 0);
  CHECK_NEAR(h.backlight.level(), cfg::kBacklightAwake, 0.01);
  CHECK(h.behavior().idle().actionCount() > 100);  // still lively
}

TEST_CASE("integration", sleep_not_caused_by_music_bluetooth_or_dashboard) {
  TodoHarness h;
  h.connectAndSync();
  REQUIRE(h.phone->inSync());
  h.media.setConnected(false);  // no music at all
  h.run(60000);
  CHECK(h.sim.app->eyes().behavior().sleepPhase() == SleepPhase::Awake);
  // Bluetooth drops and stays away.
  h.phone->disconnect(h.sim.now());
  h.run(120000);
  CHECK(h.sim.app->eyes().behavior().sleepPhase() == SleepPhase::Awake);
  // Dashboard: swipe opens it, never sleep; a double tap there neither
  // sleeps nor navigates; it returns to the awake eyes by itself.
  h.swipe(90, 280);
  h.run(400);
  CHECK(h.screen() == ScreenId::Dashboard);
  h.doubleTapAt(180, 30);  // empty area above the tiles
  h.run(300);
  CHECK(h.screen() == ScreenId::Dashboard);
  h.run(cfg::kMenuIdleReturnMs + 1000);
  CHECK(h.screen() == ScreenId::Eyes);
  CHECK(h.sim.app->eyes().behavior().sleepPhase() == SleepPhase::Awake);
  CHECK(h.sim.app->eyes().behavior().sleepCount() == 0);
}

TEST_CASE("integration", sleep_double_tap_does_not_open_dashboard) {
  TodoHarness h;
  h.doubleTapAt();
  h.run(400);
  CHECK(h.screen() == ScreenId::Eyes);
  CHECK(h.sim.app->eyes().behavior().sleepPhase() != SleepPhase::Awake);
}

TEST_CASE("integration", sleep_keeps_ble_and_sync_running) {
  TodoHarness h;
  h.connectAndSync();
  h.doubleTapAt();
  h.run(cfg::kFallAsleepCloseMs + 500);
  REQUIRE(h.sim.app->eyes().behavior().sleepPhase() == SleepPhase::Sleeping);
  // The phone changes something while the robot sleeps: it arrives.
  const int before = h.robot->state().count;
  h.phone->addTask("Im Schlaf synchronisiert", TaskPriority::High, 0, h.sim.now());
  for (int i = 0; i < 400 && !h.phone->inSync(); ++i) h.run(10);
  CHECK(h.phone->inSync());
  CHECK(h.robot->state().count == before + 1);
  // Disconnect and reconnect while asleep: still asleep, still syncing.
  h.phone->disconnect(h.sim.now());
  h.run(2000);
  h.phone->connect(*h.link, 185, h.sim.now());
  for (int i = 0; i < 400 && !h.phone->inSync(); ++i) h.run(10);
  CHECK(h.phone->inSync());
  CHECK(h.sim.app->eyes().behavior().sleepPhase() == SleepPhase::Sleeping);
  // Swiping to the dashboard and back keeps the robot asleep.
  h.swipe(90, 280);
  h.run(400);
  CHECK(h.screen() == ScreenId::Dashboard);
  h.swipe(280, 90);
  h.run(400);
  CHECK(h.screen() == ScreenId::Eyes);
  CHECK(h.sim.app->eyes().behavior().sleepPhase() == SleepPhase::Sleeping);
}
