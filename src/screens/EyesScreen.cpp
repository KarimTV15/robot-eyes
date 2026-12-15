#include "EyesScreen.h"

#include <cmath>
#include <cstdio>

#include "../common/Easing.h"
#include "../ui/Font.h"
#include "../ui/Painter.h"
#include "../ui/Theme.h"
#include "config.h"

namespace re {

namespace {

bool sameColor(const Color& a, const Color& b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

bool sameRect(const Rect& a, const Rect& b) {
  return a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1;
}

bool sameEye(const EyeFrame& a, const EyeFrame& b) {
  return a.cx == b.cx && a.cy == b.cy && a.halfW == b.halfW && a.halfH == b.halfH &&
         a.radius == b.radius && a.upperLid == b.upperLid && a.upperLidAngle == b.upperLidAngle &&
         a.lowerLid == b.lowerLid && a.lowerLidAngle == b.lowerLidAngle && a.happy == b.happy &&
         a.heart == b.heart && a.rotation == b.rotation && a.mirror == b.mirror &&
         sameColor(a.color, b.color) && a.glow == b.glow && sameRect(a.bounds, b.bounds);
}

bool sameDrink(const DrinkOverlay& a, const DrinkOverlay& b) {
  if (!a.visible && !b.visible) return true;
  return a.visible == b.visible && a.alpha == b.alpha && a.rise == b.rise && a.water == b.water &&
         a.wave == b.wave && a.pour == b.pour && a.sip == b.sip && a.text == b.text &&
         a.textAlpha == b.textAlpha;
}

const char* drinkText(uint8_t id) { return id == 2 ? "Prost!" : "Trinkpause!"; }

// Area of the glass, its pop-in travel, the pouring drops and the bubbles.
Rect drinkGlassBounds() {
  const float hw = cfg::kDrinkGlassTopWidth * 0.5f + 6.0f;
  return Rect{static_cast<int>(cfg::kDrinkGlassCx - hw), static_cast<int>(cfg::kDrinkGlassTop) - 46,
              static_cast<int>(cfg::kDrinkGlassCx + hw) + 1,
              static_cast<int>(cfg::kDrinkGlassTop + cfg::kDrinkGlassHeight) + 30};
}

Rect drinkTextBounds() {
  const Font& f = fontHeading();
  int w = f.measure(drinkText(1));
  const int w2 = f.measure(drinkText(2));
  if (w2 > w) w = w2;
  const int cx = static_cast<int>(cfg::kDisplayCenterX);
  return Rect{cx - w / 2 - 4, cfg::kDrinkTextBaseline - f.ascent() - 3, cx + w / 2 + 5,
              cfg::kDrinkTextBaseline + f.descent() + 3};
}

}  // namespace

bool sameFrame(const FrameState& a, const FrameState& b) {
  if (!sameEye(a.eyes[0], b.eyes[0]) || !sameEye(a.eyes[1], b.eyes[1])) return false;
  if (a.zzz <= 0.01f && b.zzz <= 0.01f) return true;  // Zzz invisible in both
  return a.zzz == b.zzz && a.zzzPhase == b.zzzPhase;
}

EyesScreen::EyesScreen(uint32_t seed)
    : rng_(seed), engine_(rng_), behavior_(engine_, gestures_, rng_) {}

void EyesScreen::restart(uint32_t now, bool withBoot) {
  drink_.dismiss(now);
  behavior_.reset(now, withBoot);
  lastUpdateMs_ = now;
  hasLast_ = false;
  started_ = true;
}

void EyesScreen::onEnter(uint32_t now) {
  if (!started_) {
    restart(now, true);
    return;
  }
  // Back from another screen: continue without catching up on missed time.
  lastUpdateMs_ = now;
  hasLast_ = false;
  behavior_.noteInteraction(now);
}

void EyesScreen::handleTouch(const TouchSample& sample, uint32_t now) {
  lastTouch_ = sample;
  gestures_.update(sample, now);
  GestureEvent ev;
  while (gestures_.poll(ev)) {
    if (observer_) observer_(ev, observerCtx_);
    // A tap while the drink reminder shows means "drunk": the robot sips the
    // glass empty instead of the usual tap reaction.
    if (ev.type == GestureType::Tap && drink_.awaitingTap() && behavior_.isAwake() &&
        drink_.acknowledge(now)) {
      behavior_.drinkCelebrate(now);
      continue;
    }
    // A swipe left or right opens the dashboard, awake or asleep (asleep the
    // robot keeps sleeping behind it; only a double tap wakes it). Not during
    // the short sleep / wake transitions. A double tap is never a swipe.
    const SleepPhase sp = behavior_.sleepPhase();
    if (ev.type == GestureType::Swipe && (ev.dir == SwipeDir::Right || ev.dir == SwipeDir::Left) &&
        menuAvailable_ && (sp == SleepPhase::Awake || sp == SleepPhase::Sleeping) &&
        behavior_.state() != BehaviorState::Boot) {
      nav_ = ScreenId::Dashboard;
      navDir_ = ev.dir == SwipeDir::Right ? 1 : -1;
    }
    behavior_.handleGesture(ev, now);
  }
}

void EyesScreen::update(uint32_t now) {
  uint32_t dt = now - lastUpdateMs_;
  if (dt > cfg::kMaxUpdateStepMs) dt = cfg::kMaxUpdateStepMs;
  lastUpdateMs_ = now;
  nowMs_ = now;
  behavior_.update(now);
  // Drink reminder: never while asleep (a showing glass fades away), and it
  // waits for a quiet moment so it does not interrupt a touch.
  if (drink_.awaitingTap() && !behavior_.isAwake()) drink_.dismiss(now);
  if (drink_.due(now) && behavior_.isAwake() && !gestures_.isPressed() && !behavior_.isDemoRunning() &&
      now - behavior_.lastInteractionMs() >= cfg::kDrinkQuietMs)
    startDrink(now);
  drink_.update(now);
  engine_.update(dt);
}

void EyesScreen::startDrink(uint32_t now) {
  if (drink_.start(now)) behavior_.drinkReminderStart(now);
}

bool EyesScreen::drinkNow(uint32_t now) {
  if (!behavior_.isAwake() || drink_.showing()) return false;
  startDrink(now);
  return true;
}

Rect EyesScreen::render(Canvas& canvas, bool forceFull) {
  FrameState fs = engine_.computeFrame();
  const DrinkOverlay dk = drink_.overlay(nowMs_);
  const bool drinkChanged = !sameDrink(dk, lastDrink_);
  if (!forceFull && hasLast_ && sameFrame(fs, last_) && !drinkChanged) return Rect{};
  Rect region;
  if (forceFull || !hasLast_) {
    region = canvas.bounds();
  } else {
    region = Rect::unite(last_.eyes[0].bounds, last_.eyes[1].bounds);
    region = Rect::unite(region, fs.eyes[0].bounds);
    region = Rect::unite(region, fs.eyes[1].bounds);
    if (last_.zzz > 0.01f) region = Rect::unite(region, last_.zzzBounds);
    if (fs.zzz > 0.01f) region = Rect::unite(region, fs.zzzBounds);
    if (drinkChanged || dk.visible) region = Rect::unite(region, drinkGlassBounds());
    // The text only changes while it fades in or out, or switches to "Prost!".
    if (dk.text != lastDrink_.text || dk.textAlpha != lastDrink_.textAlpha || dk.visible != lastDrink_.visible)
      region = Rect::unite(region, drinkTextBounds());
    region = Rect::intersect(region, canvas.bounds());
  }
  renderer_.render(canvas, fs, region);
  // Every pixel of region was just cleared and redrawn, so the overlay is
  // drawn clipped to it (no double blending at anti-aliased edges).
  if (dk.visible) drawDrink(canvas, dk, region);
  lastDrink_ = dk;
  last_ = fs;
  hasLast_ = true;
  return region;
}

void EyesScreen::drawDrink(Canvas& canvas, const DrinkOverlay& o, const Rect& clip) const {
  if (clip.empty() || o.alpha <= 0.0f) return;
  Painter p(canvas);
  p.setClip(clip);
  p.setCircleClip(cfg::kDisplayCenterX, cfg::kDisplayCenterY, cfg::kClipRadius);
  const uint8_t a = static_cast<uint8_t>(ease::clamp01(o.alpha) * 255.0f + 0.5f);
  const Color glass = ui::colEye();
  const Color water = ui::rgb8(110, 200, 255);
  const Color foam = ui::rgb8(205, 236, 255);

  const float cx = cfg::kDrinkGlassCx;
  const float top = cfg::kDrinkGlassTop + (1.0f - o.rise) * 26.0f;
  const float h = cfg::kDrinkGlassHeight;
  const float bot = top + h;
  const float tw = cfg::kDrinkGlassTopWidth * 0.5f, bw = cfg::kDrinkGlassBottomWidth * 0.5f;
  // Inner half width at height y (the glass narrows towards the bottom).
  auto halfAt = [&](float y) { return bw + (tw - bw) * (bot - y) / h - 3.0f; };

  // Faint glass body, then the water with a moving wavy surface.
  p.fillTriangle(cx - tw, top, cx + tw, top, cx - bw, bot, glass, static_cast<uint8_t>(a * 0.14f));
  p.fillTriangle(cx + tw, top, cx + bw, bot, cx - bw, bot, glass, static_cast<uint8_t>(a * 0.14f));
  if (o.water > 0.005f) {
    const float inner = h - 6.0f;
    const float level = bot - 3.0f - inner * o.water;
    const float amp = 1.2f + 1.6f * (o.pour > 0.0f ? o.pour : 0.0f) + 1.2f * o.sip;
    const float tau = 2.0f * ease::kPi;
    const int y0 = static_cast<int>(std::floor(level - amp - 1.0f));
    const int y1 = static_cast<int>(std::ceil(bot - 3.0f));
    for (int y = y0; y < y1; ++y) {
      const float fy = static_cast<float>(y) + 0.5f;
      const float half = halfAt(fy);
      if (half <= 0.0f) continue;
      const int x0 = static_cast<int>(std::floor(cx - half)), x1 = static_cast<int>(std::ceil(cx + half));
      for (int x = x0; x < x1; ++x) {
        const float fx = static_cast<float>(x) + 0.5f;
        const float edge = ease::clamp01(half - std::fabs(fx - cx) + 0.5f);
        const float surf = level + amp * std::sin(tau * (o.wave + (fx - cx) / (2.0f * tw)));
        const float cover = ease::clamp01(fy - surf + 0.5f) * edge;
        if (cover <= 0.0f) continue;
        const bool rim = fy - surf < 2.0f;
        p.blend(x, y, rim ? foam : water, cover, static_cast<uint8_t>(a * (rim ? 0.95f : 0.8f)));
      }
    }
    // Bubbles rising through the water (faster while drinking).
    const float waterTop = level + 3.0f;
    if (bot - 6.0f > waterTop) {
      for (int i = 0; i < 3; ++i) {
        float ph = o.wave * (o.sip > 0.0f ? 2.0f : 1.0f) + static_cast<float>(i) / 3.0f;
        ph -= std::floor(ph);
        const float by = bot - 6.0f - ph * (bot - 6.0f - waterTop);
        const float bx = cx + (static_cast<float>(i) - 1.0f) * 8.0f + 2.0f * std::sin(tau * ph + i);
        p.fillCircle(bx, by, 1.6f + 0.6f * static_cast<float>(i % 2), foam, static_cast<uint8_t>(a * 0.7f));
      }
    }
  }
  // Water pouring in: drops falling into the glass from above.
  if (o.pour > 0.0f) {
    for (int i = 0; i < 3; ++i) {
      float ph = o.wave * 1.6f + static_cast<float>(i) / 3.0f;
      ph -= std::floor(ph);
      const float dy = top - 40.0f + ph * (h * (1.0f - o.water) + 34.0f);
      const uint8_t da = static_cast<uint8_t>(a * o.pour * (ph < 0.15f ? ph / 0.15f : 1.0f));
      p.fillCircle(cx, dy, 3.4f, water, da);
      p.fillTriangle(cx - 3.0f, dy - 1.2f, cx + 3.0f, dy - 1.2f, cx, dy - 8.5f, water, da);
    }
  }
  // Glass outline and a little shine.
  p.line(cx - tw, top, cx - bw, bot, 3.0f, glass, a);
  p.line(cx + tw, top, cx + bw, bot, 3.0f, glass, a);
  p.line(cx - bw, bot, cx + bw, bot, 3.0f, glass, a);
  p.line(cx - tw + 7.0f, top + 7.0f, cx - bw + 6.0f, top + h * 0.55f, 2.0f, foam, static_cast<uint8_t>(a * 0.35f));

  if (o.text != 0 && o.textAlpha > 0.0f) {
    const uint8_t ta = static_cast<uint8_t>(ease::clamp01(o.textAlpha) * 255.0f + 0.5f);
    const Font& f = fontHeading();
    const char* txt = drinkText(o.text);
    const int x = static_cast<int>(cfg::kDisplayCenterX) - f.measure(txt) / 2;
    f.draw(canvas, x, cfg::kDrinkTextBaseline, txt, ui::colEye(), ta, clip);
  }
}

bool EyesScreen::handleCommand(const Command& cmd, uint32_t now, IOutput& out) {
  char buf[96];
  switch (cmd.type) {
    case CommandType::Emotion:
      behavior_.commandEmotion(cmd.emotion, now);
      std::snprintf(buf, sizeof(buf), "OK emotion %s\n", emotionName(cmd.emotion));
      out.write(buf);
      if (behavior_.state() == BehaviorState::Sleeping)
        out.write("note: robot is asleep (sleep has priority) - use 'wake'\n");
      return true;
    case CommandType::Look:
      behavior_.commandLook(cmd.x, cmd.y, now);
      std::snprintf(buf, sizeof(buf), "OK look %.2f %.2f\n", cmd.x, cmd.y);
      out.write(buf);
      return true;
    case CommandType::Blink:
      behavior_.commandBlink(now);
      out.write("OK blink\n");
      return true;
    case CommandType::Sleep:
      behavior_.commandSleep(now);
      out.write("OK sleep\n");
      return true;
    case CommandType::Wake:
      behavior_.commandWake(now);
      out.write("OK wake\n");
      return true;
    case CommandType::Demo:
      behavior_.commandDemo(now);
      out.write("OK demo: neutral happy sad angry tired surprised love suspicious wink\n");
      return true;
    case CommandType::Anim: {
      IdleBehavior::Action a;
      if (!IdleBehavior::actionFromName(cmd.name, a)) {
        std::snprintf(buf, sizeof(buf), "anim: unknown animation '%.15s' - see 'help'\n", cmd.name);
        out.write(buf);
      } else if (!behavior_.commandAnim(a, now)) {
        out.write("anim: robot is asleep - double tap (or 'wake') first\n");
      } else {
        std::snprintf(buf, sizeof(buf), "OK anim %s\n", IdleBehavior::actionName(a));
        out.write(buf);
      }
      return true;
    }
    case CommandType::Reset:
      restart(now, false);
      out.write("OK reset\n");
      return true;
    default:
      return false;
  }
}

void EyesScreen::describe(ScreenDebugInfo& info) const {
  info.emotion = emotionName(engine_.emotion());
  info.state = behaviorStateName(behavior_.state());
  info.animation = behavior_.animationLabel();
  info.gaze = engine_.gaze();
  info.gazeTarget = engine_.gazeTarget();
  info.touchDown = gestures_.isPressed();
  Vec2 p = gestures_.isPressed() ? gestures_.position() : gestures_.rawPosition();
  info.touchX = static_cast<int>(p.x);
  info.touchY = static_cast<int>(p.y);
  info.hasFrame = hasLast_;
  if (hasLast_) info.frame = last_;
}

}  // namespace re
