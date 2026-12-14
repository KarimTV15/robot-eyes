// Deterministic simulation of the complete application for tests: the real
// App with a manual clock, a scripted touch panel and a recording display.
#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "config.h"
#include "hardware/desktop/DesktopPlatform.h"
#include "system/App.h"

namespace test {

class RecordingDisplay : public re::IDisplay {
 public:
  int width() const override { return cfg::kDisplayWidth; }
  int height() const override { return cfg::kDisplayHeight; }
  void present(const re::Canvas&, const re::Rect& region) override {
    ++presents;
    lastRegion = region;
    pixelsPresented += static_cast<uint64_t>(region.width()) * region.height();
  }
  uint32_t presents = 0;
  uint64_t pixelsPresented = 0;
  re::Rect lastRegion;
};

class CaptureOutput : public re::IOutput {
 public:
  void write(const char* text) override {
    if (enabled) text_ += text;
  }
  std::string text_;
  bool enabled = true;
};

class SimHarness {
 public:
  explicit SimHarness(uint32_t seed = 42, bool withBoot = false)
      : fb(static_cast<size_t>(cfg::kDisplayWidth) * cfg::kDisplayHeight, 0) {
    platform.display = &display;
    platform.touch = &touch;
    platform.backlight = &backlight;
    platform.clock = &clock;
    platform.out = &out;
    app = new re::App(platform, fb.data(), seed);
    app->begin(withBoot);
  }
  ~SimHarness() { delete app; }
  SimHarness(const SimHarness&) = delete;
  SimHarness& operator=(const SimHarness&) = delete;

  // Advance simulated time in small steps, ticking the app.
  void run(uint32_t ms, uint32_t stepMs = 4) {
    uint32_t t = 0;
    while (t < ms) {
      uint32_t s = (ms - t) < stepMs ? (ms - t) : stepMs;
      clock.advanceMs(s);
      app->tick();
      t += s;
    }
  }
  void press(int x, int y) { touch.set(true, x, y); }
  void move(int x, int y) { touch.set(true, x, y); }
  void release() { touch.set(false, touch.current().x, touch.current().y); }
  void tap(int x = 180, int y = 180, uint32_t holdMs = 80) {
    press(x, y);
    run(holdMs);
    release();
  }
  // Two deliberate taps (the sleep / wake gesture), then wait until the
  // recognizer has closed the tap sequence.
  void doubleTap(int x = 180, int y = 180, uint32_t gapMs = 140) {
    tap(x, y, 70);
    run(gapMs);
    tap(x + 2, y + 1, 70);
    run(cfg::kMultiTapGapMs + 40);
  }
  // Linear drag from a to b over durationMs (finger stays down at the end).
  void dragTo(int x0, int y0, int x1, int y1, uint32_t durationMs) {
    press(x0, y0);
    run(20);
    const uint32_t steps = durationMs / 8 > 0 ? durationMs / 8 : 1;
    for (uint32_t i = 1; i <= steps; ++i) {
      int x = x0 + static_cast<int>((x1 - x0) * static_cast<int>(i) / static_cast<int>(steps));
      int y = y0 + static_cast<int>((y1 - y0) * static_cast<int>(i) / static_cast<int>(steps));
      move(x, y);
      run(8);
    }
  }
  void cmd(const char* line) { app->executeLine(line); }

  re::BehaviorState state() const { return app->eyes().behavior().state(); }
  re::Emotion emotion() const { return app->eyes().engine().emotion(); }
  re::EyesEngine& engine() { return app->eyes().engine(); }
  const re::BehaviorController& behavior() const { return app->eyes().behavior(); }
  uint32_t now() const { return clock.millis(); }

  std::vector<uint16_t> fb;
  re::ManualClock clock;
  re::DesktopTouch touch;
  re::DesktopBacklight backlight;
  RecordingDisplay display;
  CaptureOutput out;
  re::Platform platform;
  re::App* app = nullptr;
};

}  // namespace test
