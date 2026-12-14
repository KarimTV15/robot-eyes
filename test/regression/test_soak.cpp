// Extended runtime test: 30 simulated minutes of random interactions through
// the complete application (configurable via ROBOTEYES_SOAK_MINUTES).
// Checks for invariant violations (stuck states, eyes outside the screen,
// invalid values), heap allocations in the main loop and render time drift.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>

#include "config.h"
#include "hardware/desktop/SoakDriver.h"
#include "support/SimHarness.h"
#include "test_framework.h"

extern std::atomic<long long> g_allocationCount;

using namespace re;

TEST_CASE("regression", soak_30_minutes_random_interaction) {
  int minutes = 30;
  if (const char* env = std::getenv("ROBOTEYES_SOAK_MINUTES")) {
    int m = std::atoi(env);
    if (m > 0) minutes = m;
  }
  test::SimHarness h(2024, true);
  h.out.enabled = false;
  SoakDriver driver(99);

  const uint32_t totalMs = static_cast<uint32_t>(minutes) * 60u * 1000u;
  const uint32_t warmupMs = 5000;
  long long allocsAtWarmup = -1;
  double firstSegmentUs = 0, lastSegmentUs = 0;
  uint32_t firstFrames = 0, lastFrames = 0;
  uint32_t frames = 0;
  const uint32_t segmentMs = totalMs / 10;

  uint32_t elapsed = 0;
  while (elapsed < totalMs) {
    h.clock.advanceMs(4);
    elapsed += 4;
    const uint32_t now = h.clock.millis();
    driver.step(now, h.touch, *h.app);
    auto t0 = std::chrono::steady_clock::now();
    const bool rendered = h.app->tick();
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
    if (rendered) {
      ++frames;
      driver.check(now, *h.app);
      if (elapsed < segmentMs) {
        firstSegmentUs += us;
        ++firstFrames;
      } else if (elapsed >= totalMs - segmentMs) {
        lastSegmentUs += us;
        ++lastFrames;
      }
    }
    if (allocsAtWarmup < 0 && elapsed >= warmupMs) allocsAtWarmup = g_allocationCount.load();
  }
  const long long allocsInLoop = g_allocationCount.load() - allocsAtWarmup;
  const SoakStats& s = driver.stats();
  const double firstAvg = firstFrames ? firstSegmentUs / firstFrames : 0.0;
  const double lastAvg = lastFrames ? lastSegmentUs / lastFrames : 0.0;

  std::printf("    simulated %d min: %u frames, %u actions (taps %u, double %u, long %u, drags %u, swipes %u,\n"
              "    rapid %u, commands %u, long pauses %u), sleeps %u, wakes %u\n",
              minutes, frames, s.actions, s.taps, s.doubleTaps, s.longPresses, s.drags, s.swipes, s.rapidTaps,
              s.commands, s.longPauses, s.sleeps, s.wakes);
  std::printf("    avg frame cost first 10%%: %.1f us, last 10%%: %.1f us, heap allocations in loop: %lld\n",
              firstAvg, lastAvg, allocsInLoop);

  CHECK_MSG(s.violations == 0, "%u violations, first: %s", s.violations, s.firstViolation);
  CHECK_MSG(allocsInLoop == 0, "%lld heap allocations during the main loop", allocsInLoop);
  // ~60 fps of simulated time, minus the reduced sleep frame rate.
  CHECK(frames > static_cast<uint32_t>(minutes) * 60u * cfg::kSleepFps);
  CHECK(s.taps > 10 && s.drags > 5 && s.longPresses > 3 && s.swipes > 3 && s.rapidTaps > 1);
  if (minutes >= 10) {
    CHECK(s.sleeps >= 2);
    CHECK(s.wakes >= 1);
  }
  // No performance degradation over time (generous bound for noisy CI machines).
  CHECK_MSG(lastAvg <= firstAvg * 2.0 + 200.0, "frame cost grew from %.1f to %.1f us", firstAvg, lastAvg);
}
