// App: the platform independent main loop. Both the desktop emulator and the
// ESP32 firmware create their platform objects and call App::tick() forever.
#pragma once

#include <cstdint>

#include "../common/Canvas.h"
#include "../common/IBacklight.h"
#include "../common/IClock.h"
#include "../common/IDisplay.h"
#include "../common/IOutput.h"
#include "../common/ITouch.h"
#include "../input/TouchTransform.h"
#include "../screens/EyesScreen.h"
#include "../screens/ScreenManager.h"
#include "PerformanceMonitor.h"
#include "SerialConsole.h"

namespace re {

struct Platform {
  IDisplay* display = nullptr;
  ITouch* touch = nullptr;
  IBacklight* backlight = nullptr;
  IClock* clock = nullptr;
  IOutput* out = nullptr;
  ISystemInfo* system = nullptr;  // optional
};

class App {
 public:
  // framebuffer must hold display width * height RGB565 pixels.
  App(const Platform& platform, uint16_t* framebuffer, uint32_t seed);

  void begin(bool withBoot = true);
  // Non-blocking: polls touch, and when a frame is due updates and renders.
  // Returns true if a frame was rendered.
  bool tick();

  void feedConsoleChar(char c);
  void executeLine(const char* line);

  void setShowFps(bool on) { showFps_ = on; }
  void setShowDebug(bool on) { showDebug_ = on; }
  bool showFps() const { return showFps_; }
  bool showDebug() const { return showDebug_; }

  EyesScreen& eyes() { return eyes_; }
  const PerformanceMonitor& perf() const { return perf_; }
  Canvas& canvas() { return canvas_; }
  const TouchSample& lastTouch() const { return lastTouch_; }

  void printStatus();
  void printFps();

 private:
  void drawOverlay();
  void applyBacklight();

  Platform p_;
  Canvas canvas_;
  EyesScreen eyes_;
  ScreenManager screens_;
  PerformanceMonitor perf_;
  SerialConsole console_;
  TouchTransform touchTransform_;
  TouchSample lastTouch_;

  uint32_t lastTouchPollMs_ = 0;
  uint64_t nextFrameUs_ = 0;
  bool firstFrame_ = true;
  bool showFps_;
  bool showDebug_;
  bool overlayWasOn_ = false;
  float lastBacklight_ = -1.0f;
};

}  // namespace re
