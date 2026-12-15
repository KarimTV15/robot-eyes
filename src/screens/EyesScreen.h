// The robot eyes screen: gestures -> behavior -> engine -> renderer.
#pragma once

#include <cstdint>

#include "../behavior/BehaviorController.h"
#include "../behavior/DrinkReminder.h"
#include "../common/Random.h"
#include "../eyes/EyeRenderer.h"
#include "../eyes/EyesEngine.h"
#include "../input/GestureRecognizer.h"
#include "BaseScreen.h"

namespace re {

class EyesScreen : public BaseScreen {
 public:
  explicit EyesScreen(uint32_t seed);

  const char* name() const override { return "eyes"; }
  void onEnter(uint32_t now) override;
  void handleTouch(const TouchSample& sample, uint32_t now) override;
  void update(uint32_t now) override;
  Rect render(Canvas& canvas, bool forceFull) override;
  bool handleCommand(const Command& cmd, uint32_t now, IOutput& out) override;
  float backlightLevel() const override { return behavior_.backlightLevel(); }
  bool wantsLowFrameRate() const override { return behavior_.wantsLowFrameRate(); }
  void describe(ScreenDebugInfo& info) const override;
  ScreenId takeNavigation() override {
    ScreenId n = nav_;
    nav_ = ScreenId::None;
    return n;
  }
  void suppressInputUntilRelease() override { gestures_.suppressUntilRelease(); }
  // A swipe left or right opens the dashboard when it is available.
  void setMenuAvailable(bool on) { menuAvailable_ = on; }
  int navigationDirection() const override { return navDir_; }

  // Restart, optionally with the boot animation.
  void restart(uint32_t now, bool withBoot);

  EyesEngine& engine() { return engine_; }
  const EyesEngine& engine() const { return engine_; }
  BehaviorController& behavior() { return behavior_; }
  const BehaviorController& behavior() const { return behavior_; }
  GestureRecognizer& gestures() { return gestures_; }
  DrinkReminder& drink() { return drink_; }
  const DrinkReminder& drink() const { return drink_; }
  // Shows the drink reminder now (console 'drink now'). False while asleep
  // or when a glass is already showing.
  bool drinkNow(uint32_t now);
  const EyeRenderer& renderer() const { return renderer_; }
  void setRenderWorker(IWorker* worker) { renderer_.setWorker(worker); }
  // Observer for every recognized gesture (tests, logging). May be null.
  void setGestureObserver(void (*fn)(const GestureEvent&, void*), void* ctx) {
    observer_ = fn;
    observerCtx_ = ctx;
  }

 private:
  void startDrink(uint32_t now);
  void drawDrink(Canvas& canvas, const DrinkOverlay& o, const Rect& clip) const;

  Random rng_;
  EyesEngine engine_;
  GestureRecognizer gestures_;
  BehaviorController behavior_;
  EyeRenderer renderer_;
  FrameState last_;
  bool hasLast_ = false;
  DrinkReminder drink_;
  DrinkOverlay lastDrink_;
  uint32_t nowMs_ = 0;
  uint32_t lastUpdateMs_ = 0;
  bool started_ = false;
  TouchSample lastTouch_;
  void (*observer_)(const GestureEvent&, void*) = nullptr;
  void* observerCtx_ = nullptr;
  bool menuAvailable_ = false;
  int navDir_ = 0;
  ScreenId nav_ = ScreenId::None;
};

bool sameFrame(const FrameState& a, const FrameState& b);

}  // namespace re
