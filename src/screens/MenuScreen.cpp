#include "MenuScreen.h"

#include "config.h"

namespace re {

const MenuContext MenuScreen::kEmpty{};

void MenuScreen::onEnter(uint32_t now) {
  lastTouchMs_ = now;
  nowMs_ = now;
  pressed_ = kNoButton;
  hasDrawn_ = false;
  nav_ = ScreenId::None;
}

void MenuScreen::handleTouch(const TouchSample& sample, uint32_t now) {
  nowMs_ = now;
  if (sample.pressed) lastTouchMs_ = now;
  const TapSwipe::Event ev = touch_.update(sample, now);
  // Pressed look: finger down, not moved away, after a short delay.
  if (touch_.down() && !touch_.moved() && now - touch_.downMs() >= cfg::kMenuPressFeedbackMs)
    pressed_ = hitTest(touch_.startX(), touch_.startY());
  else
    pressed_ = kNoButton;
  switch (ev) {
    case TapSwipe::Event::Tap: {
      const int id = hitTest(touch_.tapX(), touch_.tapY());
      if (id == kBackButton) navigate(backTarget(), +1);
      else if (id != kNoButton) onButton(id, now);
      break;
    }
    case TapSwipe::Event::SwipeLeft: navigate(backTarget(), -1); break;
    case TapSwipe::Event::SwipeRight: navigate(backTarget(), +1); break;
    case TapSwipe::Event::None: break;
  }
}

void MenuScreen::update(uint32_t now) {
  nowMs_ = now;
  if (now - lastTouchMs_ >= cfg::kMenuIdleReturnMs && nav_ == ScreenId::None) navigate(ScreenId::Eyes, 0);
  tick(now);
}

Rect MenuScreen::render(Canvas& canvas, bool forceFull) {
  const uint32_t key = viewKey(nowMs_) * 31u + static_cast<uint32_t>(pressed_ + 7);
  if (!forceFull && hasDrawn_ && key == lastKey_) return Rect{};
  lastKey_ = key;
  hasDrawn_ = true;
  canvas.fill(ui::background565());
  Painter p(canvas);
  p.setCircleClip(cfg::kDisplayCenterX, cfg::kDisplayCenterY, cfg::kClipRadius);
  draw(canvas, p, nowMs_);
  return canvas.bounds();
}

float MenuScreen::backlightLevel() const { return cfg::kBacklightAwake; }

void MenuScreen::describe(ScreenDebugInfo& info) const {
  info.state = name();
  info.emotion = "-";
  info.animation = pressed_ != kNoButton ? "pressed" : "idle";
  info.touchDown = touch_.down();
  info.touchX = touch_.x();
  info.touchY = touch_.y();
}

}  // namespace re
