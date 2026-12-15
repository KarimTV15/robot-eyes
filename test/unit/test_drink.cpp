// DrinkReminder timing logic (DRINK_REMINDER.md).
#include <cstdint>

#include "behavior/DrinkReminder.h"
#include "config.h"
#include "test_framework.h"

using namespace re;

namespace {
constexpr uint32_t kMin = 60000u;
}

TEST_CASE("unit", drink_due_after_interval_only) {
  DrinkReminder d;
  d.begin(1000, 60);
  CHECK(d.phase() == DrinkPhase::Waiting);
  CHECK(!d.due(1000));
  CHECK(!d.due(1000 + 60 * kMin - 1));
  CHECK(d.due(1000 + 60 * kMin));
  CHECK(d.msUntilDue(1000) == 60 * kMin);
  CHECK(d.msUntilDue(1000 + 60 * kMin + 5) == 0);
}

TEST_CASE("unit", drink_off_is_never_due) {
  DrinkReminder d;
  d.begin(0, 0);
  CHECK(d.phase() == DrinkPhase::Off);
  for (uint32_t t = 0; t < 10u * 60u * kMin; t += kMin) CHECK(!d.due(t));
  CHECK(d.msUntilDue(5) == UINT32_MAX);
}

TEST_CASE("unit", drink_scene_phases_and_tap) {
  DrinkReminder d;
  d.begin(0, 45);
  const uint32_t t0 = 45 * kMin;
  REQUIRE(d.due(t0));
  REQUIRE(d.start(t0));
  CHECK(!d.due(t0));
  CHECK(d.phase() == DrinkPhase::Appear);
  CHECK(d.overlay(t0).visible);
  CHECK(d.overlay(t0).text == 1);
  d.update(t0 + cfg::kDrinkAppearMs);
  CHECK(d.phase() == DrinkPhase::Fill);
  // water rises while it pours
  const float w1 = d.overlay(t0 + cfg::kDrinkAppearMs + cfg::kDrinkFillMs / 4).water;
  const float w2 = d.overlay(t0 + cfg::kDrinkAppearMs + cfg::kDrinkFillMs * 3 / 4).water;
  CHECK(w2 > w1);
  CHECK(d.overlay(t0 + cfg::kDrinkAppearMs + 100).pour > 0.0f);
  const uint32_t tHold = t0 + cfg::kDrinkAppearMs + cfg::kDrinkFillMs;
  d.update(tHold);
  CHECK(d.phase() == DrinkPhase::Hold);
  CHECK_NEAR(d.overlay(tHold).water, cfg::kDrinkFullLevel, 1e-4);
  CHECK(d.awaitingTap());
  // the tap: drinking empties the glass, then it vanishes
  REQUIRE(d.acknowledge(tHold + 5000));
  CHECK(d.phase() == DrinkPhase::Sip);
  CHECK(d.drunkCount() == 1);
  CHECK(d.overlay(tHold + 5000).text == 2);  // "Prost!"
  CHECK(!d.acknowledge(tHold + 5100));      // only once
  const float during = d.overlay(tHold + 5000 + cfg::kDrinkSipMs / 2).water;
  CHECK(during < cfg::kDrinkFullLevel);
  d.update(tHold + 5000 + cfg::kDrinkSipMs);
  CHECK(d.phase() == DrinkPhase::Vanish);
  CHECK(d.overlay(tHold + 5000 + cfg::kDrinkSipMs).water <= 1e-4f);
  d.update(tHold + 5000 + cfg::kDrinkSipMs + cfg::kDrinkVanishMs);
  CHECK(d.phase() == DrinkPhase::Waiting);
  CHECK(!d.overlay(tHold + 5000 + cfg::kDrinkSipMs + cfg::kDrinkVanishMs).visible);
  // The rhythm counts from the moment the glass appeared.
  CHECK(!d.due(t0 + 45 * kMin - 1));
  CHECK(d.due(t0 + 45 * kMin));
  CHECK(d.shownCount() == 1);
  CHECK(d.missedCount() == 0);
}

TEST_CASE("unit", drink_missed_without_tap) {
  DrinkReminder d;
  d.begin(0, 60);
  REQUIRE(d.start(10));
  d.update(10 + cfg::kDrinkAppearMs + cfg::kDrinkFillMs + cfg::kDrinkHoldMs + cfg::kDrinkVanishMs + 10);
  CHECK(d.phase() == DrinkPhase::Waiting);
  CHECK(d.missedCount() == 1);
  CHECK(d.drunkCount() == 0);
}

TEST_CASE("unit", drink_dismiss_is_quiet_and_not_drunk) {
  DrinkReminder d;
  d.begin(0, 60);
  REQUIRE(d.start(0));
  d.update(1500);
  d.dismiss(1500);
  CHECK(d.phase() == DrinkPhase::Vanish);
  CHECK(!d.awaitingTap());
  CHECK(!d.acknowledge(1600));
  CHECK(d.drunkCount() == 0);
  CHECK(d.overlay(1500).text == 1);
  d.update(1500 + cfg::kDrinkVanishMs);
  CHECK(d.phase() == DrinkPhase::Waiting);
  CHECK(d.start(5000));  // can start again
}

TEST_CASE("unit", drink_cycle_interval_and_settings_version) {
  DrinkReminder d;
  d.begin(0, 60);
  const uint32_t v0 = d.settingsVersion();
  CHECK(d.cycleInterval(100) == 45);
  CHECK(d.intervalMin() == 45);
  CHECK(d.settingsVersion() != v0);
  CHECK(d.due(100 + 45 * kMin));
  CHECK(d.cycleInterval(200) == 0);
  CHECK(d.phase() == DrinkPhase::Off);
  CHECK(!d.due(200 + 500 * kMin));
  CHECK(d.cycleInterval(300) == 60);
  CHECK(d.phase() == DrinkPhase::Waiting);
  CHECK(d.due(300 + 60 * kMin));
  // switching off while the glass shows fades it away
  REQUIRE(d.start(400));
  d.setInterval(0, 500);
  CHECK(d.phase() == DrinkPhase::Vanish);
  d.update(500 + cfg::kDrinkVanishMs);
  CHECK(d.phase() == DrinkPhase::Off);
  // out of range is clamped
  d.setInterval(100000, 600);
  CHECK(d.intervalMin() == cfg::kDrinkMaxIntervalMin);
}

TEST_CASE("unit", drink_survives_millis_wraparound) {
  DrinkReminder d;
  const uint32_t start = UINT32_MAX - 10u * kMin;
  d.begin(start, 45);
  CHECK(!d.due(start + 30 * kMin));  // wrapped, still not due
  CHECK(d.due(start + 45 * kMin));
}

TEST_CASE("unit", drink_late_update_jumps_ahead) {
  DrinkReminder d;
  d.begin(0, 60);
  REQUIRE(d.start(0));
  d.update(cfg::kDrinkAppearMs + cfg::kDrinkFillMs + 50);  // one late call passes two phases
  CHECK(d.phase() == DrinkPhase::Hold);
}
