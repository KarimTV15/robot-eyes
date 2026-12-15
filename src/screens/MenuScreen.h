// Common base of the dashboard and its section screens: tap/swipe handling,
// pressed-button feedback, "back" navigation, idle return to the eyes and
// redraw-only-on-change. Subclasses describe buttons and draw the content.
#pragma once

#include <cstdint>

#include "../common/IOutput.h"
#include "../behavior/DrinkReminder.h"
#include "../media/Media.h"
#include "../sync/RobotLink.h"
#include "../system/PerformanceMonitor.h"
#include "../ui/Painter.h"
#include "../ui/TapSwipe.h"
#include "../ui/Theme.h"
#include "BaseScreen.h"

namespace re {

// What the menu screens read. Every pointer may be null (feature absent).
struct MenuContext {
  RobotLink* link = nullptr;
  IMediaSource* media = nullptr;
  ISystemInfo* system = nullptr;
  const PerformanceMonitor* perf = nullptr;
  DrinkReminder* drink = nullptr;  // device screen: interval button
};

class MenuScreen : public BaseScreen {
 public:
  static constexpr int kNoButton = -1;
  static constexpr int kBackButton = 1000;

  void onEnter(uint32_t now) override;
  void handleTouch(const TouchSample& sample, uint32_t now) override;
  void update(uint32_t now) override;
  Rect render(Canvas& canvas, bool forceFull) override;
  float backlightLevel() const override;
  ScreenId takeNavigation() override {
    const ScreenId n = nav_;
    nav_ = ScreenId::None;
    return n;
  }
  int navigationDirection() const override { return navDir_; }
  void suppressInputUntilRelease() override { touch_.suppressUntilRelease(); }
  void describe(ScreenDebugInfo& info) const override;

  // Tests / console / emulator keys: act as if the button was tapped.
  void pressButton(int id, uint32_t now) { onButton(id, now); }
  void setContext(const MenuContext* ctx) { ctx_ = ctx; }

 protected:
  // Button under (x, y), or kNoButton. kBackButton = go up one level.
  virtual int hitTest(int x, int y) const = 0;
  virtual void onButton(int id, uint32_t now) = 0;
  // Everything that changes the picture (except the pressed button, which
  // the base adds). Equal keys = no redraw.
  virtual uint32_t viewKey(uint32_t now) const = 0;
  virtual void draw(Canvas& c, Painter& p, uint32_t now) = 0;
  // Where a horizontal swipe goes (default: one level up).
  virtual ScreenId backTarget() const { return ScreenId::Dashboard; }
  virtual void tick(uint32_t now) { static_cast<void>(now); }

  void navigate(ScreenId id, int dir = 0) {
    nav_ = id;
    navDir_ = dir;
  }
  // Button currently held down (for the pressed look), or kNoButton.
  int pressedButton() const { return pressed_; }
  uint32_t now() const { return nowMs_; }
  const MenuContext& ctx() const { return ctx_ ? *ctx_ : kEmpty; }

 private:
  static const MenuContext kEmpty;
  const MenuContext* ctx_ = nullptr;
  TapSwipe touch_;
  ScreenId nav_ = ScreenId::None;
  int navDir_ = 0;
  int pressed_ = kNoButton;
  uint32_t lastTouchMs_ = 0;
  uint32_t nowMs_ = 0;
  uint32_t lastKey_ = 0;
  bool hasDrawn_ = false;
};

}  // namespace re
