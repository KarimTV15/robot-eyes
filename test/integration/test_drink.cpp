// The drink reminder in the complete app (DRINK_REMINDER.md): it appears on
// its own after the interval, a tap means "drunk", it never shows or wakes
// the robot while asleep, waits while another screen is shown, and the
// interval chosen on the robot survives a restart.
#include <cstdint>
#include <map>
#include <string>

#include "config.h"
#include "support/SimHarness.h"
#include "test_framework.h"

using namespace re;

namespace {

constexpr uint32_t kMin = 60000u;

const DrinkReminder& drink(test::SimHarness& h) { return h.app->eyes().drink(); }

// Light water-blue pixels inside the glass area (the water itself).
int waterPixels(const std::vector<uint16_t>& fb) {
  int n = 0;
  for (int y = static_cast<int>(cfg::kDrinkGlassTop); y < static_cast<int>(cfg::kDrinkGlassTop + cfg::kDrinkGlassHeight);
       ++y)
    for (int x = 150; x < 210; ++x) {
      const uint16_t p = fb[static_cast<size_t>(y) * cfg::kDisplayWidth + x];
      const int r = (p >> 11) & 0x1F, g = (p >> 5) & 0x3F;
      if (r >= 10 && g >= 40) ++n;  // much lighter than the dark background
    }
  return n;
}

class MemorySettings : public ISettings {
 public:
  uint32_t getU32(const char* key, uint32_t fallback) override {
    const auto it = v.find(key);
    return it == v.end() ? fallback : it->second;
  }
  void setU32(const char* key, uint32_t value) override {
    v[key] = value;
    ++writes;
  }
  std::map<std::string, uint32_t> v;
  int writes = 0;
};

}  // namespace

TEST_CASE("integration", drink_default_is_every_hour) {
  test::SimHarness h(301);
  CHECK(drink(h).intervalMin() == cfg::kDrinkDefaultIntervalMin);
  static_assert(cfg::kDrinkDefaultIntervalMin == 60, "default: every hour");
  h.run(59 * kMin, 100);
  CHECK(!drink(h).showing());
  h.run(kMin + cfg::kDrinkQuietMs + 500, 20);
  CHECK(drink(h).showing());
  CHECK(drink(h).shownCount() == 1);
}

TEST_CASE("integration", drink_appears_fills_and_tap_drinks) {
  test::SimHarness h(302);
  h.cmd("drink 1");
  CHECK(h.out.text_.find("OK drink reminder every 1 min") != std::string::npos);
  h.run(kMin - 1000, 50);
  CHECK(drink(h).phase() == DrinkPhase::Waiting);
  CHECK(waterPixels(h.fb) == 0);
  h.run(1000 + cfg::kDrinkQuietMs + 200, 10);
  REQUIRE(drink(h).showing());
  CHECK(h.behavior().sleepPhase() == SleepPhase::Awake);
  // eyes notice the glass, water pours in, glass full
  h.run(cfg::kDrinkAppearMs + cfg::kDrinkFillMs + 300, 10);
  CHECK(drink(h).phase() == DrinkPhase::Hold);
  CHECK_MSG(waterPixels(h.fb) > 300, "glass looks empty (%d water pixels)", waterPixels(h.fb));
  // tap = drunk: happy eyes, the glass empties
  h.tap(180, 180, 80);
  h.run(cfg::kMultiTapGapMs + 60, 10);
  CHECK(drink(h).phase() == DrinkPhase::Sip);
  CHECK(drink(h).drunkCount() == 1);
  CHECK(h.emotion() == Emotion::Happy);
  h.run(cfg::kDrinkSipMs + cfg::kDrinkVanishMs + 200, 10);
  CHECK(drink(h).phase() == DrinkPhase::Waiting);
  CHECK(waterPixels(h.fb) == 0);
  CHECK(h.behavior().sleepCount() == 0);
  // and again one interval after it appeared
  h.run(kMin, 50);
  CHECK(drink(h).shownCount() == 2);
}

TEST_CASE("integration", drink_never_while_asleep_and_never_wakes) {
  test::SimHarness h(303);
  h.cmd("drink 1");
  h.doubleTap();
  h.run(cfg::kFallAsleepCloseMs + 300);
  REQUIRE(h.behavior().sleepPhase() == SleepPhase::Sleeping);
  h.run(3 * kMin, 50);
  CHECK(h.behavior().sleepPhase() == SleepPhase::Sleeping);  // the reminder never wakes the robot
  CHECK(!drink(h).showing());
  CHECK(drink(h).shownCount() == 0);
  CHECK(waterPixels(h.fb) == 0);
  // woken by the double tap: the overdue glass comes after the wake-up
  h.doubleTap();
  h.run(cfg::kWakeReactionAtMs + cfg::kWakeReactionMs + cfg::kDrinkQuietMs + 1500, 10);
  CHECK(h.behavior().isAwake());
  CHECK(drink(h).showing());
}

TEST_CASE("integration", drink_sleep_double_tap_hides_glass_not_drunk) {
  test::SimHarness h(304);
  h.run(500);
  h.cmd("drink now");
  CHECK(h.out.text_.find("OK drink reminder shown") != std::string::npos);
  h.run(cfg::kDrinkAppearMs + 400, 10);
  REQUIRE(drink(h).awaitingTap());
  h.doubleTap();  // the sleep gesture, not a "drunk" tap
  CHECK(drink(h).drunkCount() == 0);
  CHECK(h.behavior().sleepCount() == 1);
  h.run(cfg::kDrinkVanishMs + 100, 10);
  CHECK(!drink(h).showing());
  // asleep: 'drink now' is refused
  h.out.text_.clear();
  h.cmd("drink now");
  CHECK(h.out.text_.find("ERR robot is asleep") != std::string::npos);
}

TEST_CASE("integration", drink_missed_glass_goes_away) {
  test::SimHarness h(305);
  h.run(300);
  h.cmd("drink now");
  h.run(cfg::kDrinkAppearMs + cfg::kDrinkFillMs + cfg::kDrinkHoldMs + cfg::kDrinkVanishMs + 500, 50);
  CHECK(!drink(h).showing());
  CHECK(drink(h).missedCount() == 1);
  CHECK(h.behavior().sleepPhase() == SleepPhase::Awake);
}

TEST_CASE("integration", drink_waits_for_the_eyes_screen) {
  test::SimHarness h(306);
  h.cmd("drink 2");
  h.cmd("device");
  // Stay on the dashboard sections (each switch counts as activity, so the
  // menu's idle return does not kick in).
  const char* screens[] = {"music", "device", "bt"};
  for (int i = 0; i < 3; ++i) {
    h.run(50000, 50);
    h.cmd(screens[i]);
  }
  h.run(5000, 50);
  CHECK(h.app->activeScreen() != ScreenId::Eyes);
  CHECK(drink(h).due(h.now()));
  CHECK(!drink(h).showing());
  h.cmd("eyes");
  h.run(cfg::kDrinkQuietMs + 800, 10);
  CHECK_MSG(drink(h).showing(), "phase %s state %s screen %d out: %s", drinkPhaseName(drink(h).phase()),
            behaviorStateName(h.behavior().state()), static_cast<int>(h.app->activeScreen()), h.out.text_.c_str());
}

TEST_CASE("integration", drink_off_never_shows) {
  test::SimHarness h(307);
  h.cmd("drink off");
  CHECK(h.out.text_.find("OK drink reminder off") != std::string::npos);
  h.run(3 * 60 * kMin, 200);
  CHECK(drink(h).shownCount() == 0);
  h.out.text_.clear();
  h.cmd("drink");
  CHECK(h.out.text_.find("drink: off") != std::string::npos);
}

TEST_CASE("integration", drink_interval_button_is_saved_and_restored) {
  MemorySettings settings;
  {
    test::SimHarness h(308);
    h.app->attachSettings(&settings);
    h.app->begin(false);  // again, now with the settings
    CHECK(drink(h).intervalMin() == 60);
    h.cmd("device");
    h.run(500);
    h.app->device().pressButton(DeviceScreen::kDrinkButton, h.now());
    h.run(100);
    CHECK(drink(h).intervalMin() == 45);
    CHECK(settings.v["drinkMin"] == 45);
    h.run(5000);
    CHECK(settings.writes == 1);  // only on change, not per frame
  }
  test::SimHarness h2(309);
  h2.app->attachSettings(&settings);
  h2.app->begin(false);
  CHECK(drink(h2).intervalMin() == 45);
  h2.out.text_.clear();
  h2.cmd("drink");
  CHECK(h2.out.text_.find("every 45 min") != std::string::npos);
}
