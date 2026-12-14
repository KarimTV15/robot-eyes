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
#include "../common/IWorker.h"
#include "../input/TouchTransform.h"
#include "../screens/EyesScreen.h"
#include "../screens/ScreenManager.h"
#include "../screens/TodoScreen.h"
#include "../sync/RobotLink.h"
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
  IWorker* worker = nullptr;      // optional second core for rendering
};

class App {
 public:
  // framebuffer must hold display width * height RGB565 pixels.
  App(const Platform& platform, uint16_t* framebuffer, uint32_t seed);

  void begin(bool withBoot = true);
  // Non-blocking: polls touch, and when a frame is due updates and renders.
  // Returns true if a frame was rendered.
  bool tick();

  // Enables the to-do list (swipe right) backed by the given sync engine.
  // The App calls link->update() every tick. Optional.
  void attachTodo(RobotLink* link);
  // Switches screens with the slide transition (also used by the console).
  bool showScreen(ScreenId id);
  ScreenId activeScreen() const;
  bool inTransition() const { return transition_ != Transition::None; }

  void feedConsoleChar(char c);
  // Redraw the whole screen on the next frame (after diagnostics drew over it).
  void forceFullRedraw() { forceNext_ = true; }
  void executeLine(const char* line);

  void setShowFps(bool on) { showFps_ = on; }
  void setShowDebug(bool on) { showDebug_ = on; }
  bool showFps() const { return showFps_; }
  bool showDebug() const { return showDebug_; }

  EyesScreen& eyes() { return eyes_; }
  TodoScreen& todo() { return todo_; }
  const PerformanceMonitor& perf() const { return perf_; }
  Canvas& canvas() { return canvas_; }
  const TouchSample& lastTouch() const { return lastTouch_; }

  void printStatus();
  void printFps();

 private:
  void drawOverlay();
  void drawPairing();
  void runTransition(uint32_t now, uint64_t nowUs);
  void printTasks();
  void printBle();
  int indexOf(ScreenId id) const;
  void applyBacklight();

  Platform p_;
  Canvas canvas_;
  EyesScreen eyes_;
  TodoScreen todo_;
  RobotLink* link_ = nullptr;
  int eyesIndex_ = -1;
  int todoIndex_ = -1;

  enum class Transition : uint8_t { None, Out, In };
  Transition transition_ = Transition::None;
  int transitionFrom_ = -1;
  int transitionTo_ = -1;
  int transitionDir_ = 1;  // +1: content moves right
  uint32_t transitionStartMs_ = 0;
  bool pairingShown_ = false;
  bool forceNext_ = false;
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
