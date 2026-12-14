#include "EyesEngine.h"

#include <cmath>

#include "EyeRenderer.h"
#include "config.h"

namespace re {

namespace {

float phaseOf(uint32_t timeMs, float periodMs) {
  if (periodMs <= 1.0f) return 0.0f;
  uint32_t p = static_cast<uint32_t>(periodMs);
  return static_cast<float>(timeMs % p) / periodMs;
}

}  // namespace

EyesEngine::EyesEngine(Random& rng) : rng_(rng), gazeSmoothTime_(cfg::kGazeSmoothTime) {
  reset();
}

void EyesEngine::reset(Emotion initial) {
  emotions_.snapTo(initial);
  gazeTarget_ = Vec2{};
  gazeX_.reset(0.0f);
  gazeY_.reset(0.0f);
  gazeSmoothTime_ = cfg::kGazeSmoothTime;
  microTarget_ = Vec2{};
  microX_.reset(0.0f);
  microY_.reset(0.0f);
  microTimerMs_ = static_cast<int32_t>(cfg::kMicroMoveIntervalMinMs);
  blinkPhase_ = BlinkPhase::Open;
  blinkPhaseMs_ = 0;
  blinkPendingDouble_ = false;
  blinkAmount_ = 0.0f;
  zzzTarget_ = 0.0f;
  zzz_.reset(0.0f);
  sleepBreathTarget_ = 0.0f;
  sleepBreath_.reset(0.0f);
  timeMs_ = 0;
  scheduleNextBlink();
}

void EyesEngine::setEmotion(Emotion e, float intensity, int transitionMs) {
  emotions_.setTarget(e, intensity, transitionMs);
}

void EyesEngine::setGazeTarget(float gx, float gy) {
  gazeTarget_.x = ease::clampf(gx, -1.0f, 1.0f);
  gazeTarget_.y = ease::clampf(gy, -1.0f, 1.0f);
}

void EyesEngine::scheduleNextBlink() {
  blinkCountdownMs_ =
      static_cast<float>(rng_.rangeU32(cfg::kBlinkIntervalMinMs, cfg::kBlinkIntervalMaxMs));
}

void EyesEngine::blink(bool doubleBlink) {
  if (blinkPhase_ == BlinkPhase::Open) {
    blinkPhase_ = BlinkPhase::Closing;
    blinkPhaseMs_ = 0;
    blinkPendingDouble_ = doubleBlink;
    ++blinkCount_;
  } else if (doubleBlink) {
    blinkPendingDouble_ = true;
  }
}

void EyesEngine::updateBlink(uint32_t dtMs, float blinkRate) {
  if (blinkPhase_ == BlinkPhase::Open) {
    if (autoBlink_ && blinkRate > 0.0f) {
      blinkCountdownMs_ -= static_cast<float>(dtMs) * blinkRate;
      if (blinkCountdownMs_ <= 0.0f) {
        blink(rng_.chance(cfg::kDoubleBlinkChance));
        scheduleNextBlink();
      }
    }
    blinkAmount_ = 0.0f;
    return;
  }
  blinkPhaseMs_ += dtMs;
  // Advance through phases; a long dt may skip several.
  for (int guard = 0; guard < 6; ++guard) {
    uint32_t len = 0;
    switch (blinkPhase_) {
      case BlinkPhase::Closing: len = cfg::kBlinkCloseMs; break;
      case BlinkPhase::Closed: len = cfg::kBlinkClosedHoldMs; break;
      case BlinkPhase::Opening: len = cfg::kBlinkOpenMs; break;
      case BlinkPhase::Gap: len = cfg::kDoubleBlinkGapMs; break;
      case BlinkPhase::Open: len = 0; break;
    }
    if (blinkPhase_ == BlinkPhase::Open || blinkPhaseMs_ < len) break;
    blinkPhaseMs_ -= len;
    switch (blinkPhase_) {
      case BlinkPhase::Closing: blinkPhase_ = BlinkPhase::Closed; break;
      case BlinkPhase::Closed: blinkPhase_ = BlinkPhase::Opening; break;
      case BlinkPhase::Opening:
        if (blinkPendingDouble_) {
          blinkPendingDouble_ = false;
          blinkPhase_ = BlinkPhase::Gap;
        } else {
          blinkPhase_ = BlinkPhase::Open;
          blinkPhaseMs_ = 0;
        }
        break;
      case BlinkPhase::Gap:
        blinkPhase_ = BlinkPhase::Closing;
        ++blinkCount_;
        break;
      case BlinkPhase::Open: break;
    }
  }
  switch (blinkPhase_) {
    case BlinkPhase::Closing:
      blinkAmount_ = ease::easeInCubic(static_cast<float>(blinkPhaseMs_) / cfg::kBlinkCloseMs);
      break;
    case BlinkPhase::Closed: blinkAmount_ = 1.0f; break;
    case BlinkPhase::Opening:
      blinkAmount_ =
          1.0f - ease::easeOutCubic(static_cast<float>(blinkPhaseMs_) / cfg::kBlinkOpenMs);
      break;
    case BlinkPhase::Gap:
    case BlinkPhase::Open: blinkAmount_ = 0.0f; break;
  }
}

void EyesEngine::update(uint32_t dtMs) {
  timeMs_ += dtMs;
  const float dt = static_cast<float>(dtMs) * 0.001f;
  emotions_.update(dtMs);
  const FaceParams& face = emotions_.current();

  float speed = face.gazeSpeed < 0.2f ? 0.2f : face.gazeSpeed;
  float smooth = gazeSmoothTime_ / speed;
  gazeX_.update(gazeTarget_.x, smooth, dt);
  gazeY_.update(gazeTarget_.y, smooth, dt);

  if (microEnabled_) {
    microTimerMs_ -= static_cast<int32_t>(dtMs);
    if (microTimerMs_ <= 0) {
      microTarget_.x = rng_.range(-cfg::kMicroMoveAmount, cfg::kMicroMoveAmount);
      microTarget_.y = rng_.range(-cfg::kMicroMoveAmount, cfg::kMicroMoveAmount) * 0.7f;
      microTimerMs_ = static_cast<int32_t>(
          rng_.rangeU32(cfg::kMicroMoveIntervalMinMs, cfg::kMicroMoveIntervalMaxMs));
    }
  } else {
    microTarget_ = Vec2{};
  }
  microX_.update(microTarget_.x, cfg::kMicroMoveSmoothTime, dt);
  microY_.update(microTarget_.y, cfg::kMicroMoveSmoothTime, dt);

  updateBlink(dtMs, face.blinkRate);
  zzz_.update(zzzTarget_, 0.5f, dt);
  sleepBreath_.update(sleepBreathTarget_, 0.6f, dt);
}

void EyesEngine::buildEye(int index, const EyeParams& p, float offX, float offY, float shrink,
                          float gx, EyeFrame& out) const {
  const float innerSign = index == 0 ? 1.0f : -1.0f;
  const float homeX = cfg::kDisplayCenterX + (index == 0 ? -0.5f : 0.5f) * cfg::kEyeSpacing;
  const float homeY = cfg::kDisplayCenterY + cfg::kEyeOffsetY;

  float breathing =
      1.0f + cfg::kBreathingAmplitude *
                 std::sin(2.0f * ease::kPi * phaseOf(timeMs_, static_cast<float>(cfg::kBreathingPeriodMs)));
  float persp = 1.0f + cfg::kGazePerspective * gx * (index == 0 ? -1.0f : 1.0f);
  float pulse = 1.0f;
  if (p.heart > 0.01f) {
    float s = std::sin(2.0f * ease::kPi * phaseOf(timeMs_, 1000.0f / cfg::kHeartPulseHz));
    s = s > 0.0f ? s : 0.0f;
    pulse += cfg::kHeartPulseAmount * p.heart * s * s * s * s;
  }
  const float scale = p.scale * breathing * persp * pulse * shrink;

  float bob = 0.0f;
  if (p.happy > 0.01f) {
    bob = std::sin(2.0f * ease::kPi * phaseOf(timeMs_, 1000.0f / cfg::kHappyBounceHz)) *
          cfg::kHappyBouncePx * p.happy;
  }

  const float w = p.width * scale;
  const float fullH = p.height * scale;
  float closed = ease::clamp01(p.closed);
  if (blinkAmount_ > closed) closed = blinkAmount_;
  float h = fullH * (1.0f - closed);
  if (h < cfg::kClosedEyeThickness) h = cfg::kClosedEyeThickness;
  float sleepGlow = 1.0f;
  if (sleepBreath_.value > 0.01f) {
    // In: 0 -> 1 -> 0 over one period (smooth, starts at rest).
    const float s = 0.5f - 0.5f * std::cos(2.0f * ease::kPi *
                                           phaseOf(timeMs_, static_cast<float>(cfg::kSleepBreathPeriodMs)));
    const float k = sleepBreath_.value;
    h += cfg::kSleepBreathSwellPx * s * k;
    offY -= cfg::kSleepBreathBobPx * s * k;
    sleepGlow = 1.0f + cfg::kSleepBreathGlow * (2.0f * s - 1.0f) * k;
  }

  out.cx = homeX + p.offsetX * innerSign + offX;
  out.cy = homeY + p.offsetY + offY + bob;
  out.halfW = w * 0.5f;
  out.halfH = h * 0.5f;
  out.fullHeight = fullH;
  out.radius = p.radius * scale;
  out.upperLid = p.upperLid;
  out.upperLidAngle = p.upperLidAngle;
  out.lowerLid = p.lowerLid;
  out.lowerLidAngle = p.lowerLidAngle;
  out.happy = p.happy;
  out.heart = p.heart;
  out.mirror = index == 1;
  out.rotation = index == 0 ? p.rotation : -p.rotation;
  const float br = p.brightness * sleepGlow;
  out.color = Color{p.color.r * br, p.color.g * br, p.color.b * br};
  out.glow = ease::clamp01(cfg::kGlowIntensity * p.glow);
  out.bounds = computeEyeBounds(out);
}

FrameState EyesEngine::computeFrame() const {
  const FaceParams& face = emotions_.current();
  float gx = ease::clampf(gazeX_.value + microX_.value + face.gazeBiasX, -1.2f, 1.2f);
  float gy = ease::clampf(gazeY_.value + microY_.value + face.gazeBiasY, -1.2f, 1.2f);
  const float ox = gx * cfg::kGazeRangeX;
  const float oy = gy * cfg::kGazeRangeY;

  FrameState fs;
  auto build = [&](float k, float shrink) {
    buildEye(0, face.left, ox * k, oy * k, shrink, gx * k, fs.eyes[0]);
    buildEye(1, face.right, ox * k, oy * k, shrink, gx * k, fs.eyes[1]);
  };
  auto fits = [&]() {
    for (int i = 0; i < 2; ++i) {
      if (eyeMaxRadius(fs.eyes[i], cfg::kDisplayCenterX, cfg::kDisplayCenterY) > cfg::kSafeRadius)
        return false;
    }
    return true;
  };

  float k = 1.0f, shrink = 1.0f;
  build(k, shrink);
  if (!fits()) {
    build(0.0f, 1.0f);
    if (fits()) {
      float lo = 0.0f, hi = 1.0f;
      for (int i = 0; i < 12; ++i) {
        float mid = 0.5f * (lo + hi);
        build(mid, 1.0f);
        if (fits()) lo = mid; else hi = mid;
      }
      k = lo;
    } else {
      // Even centered the eyes are too large: shrink them.
      k = 0.0f;
      float lo = 0.3f, hi = 1.0f;
      for (int i = 0; i < 12; ++i) {
        float mid = 0.5f * (lo + hi);
        build(0.0f, mid);
        if (fits()) lo = mid; else hi = mid;
      }
      shrink = lo;
    }
    build(k, shrink);
  }
  lastClamp_ = k * shrink;

  fs.zzz = zzz_.value;
  fs.zzzPhase = phaseOf(timeMs_, static_cast<float>(cfg::kZzzCycleMs));
  ZGlyph glyphs[3];
  fs.zzzBounds = zzzLayout(fs, glyphs);
  return fs;
}

}  // namespace re
