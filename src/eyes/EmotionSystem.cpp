#include "EmotionSystem.h"

#include "config.h"

namespace re {

namespace {

EyeParams baseEye() {
  EyeParams e;
  e.width = cfg::kEyeWidth;
  e.height = cfg::kEyeHeight;
  e.radius = cfg::kEyeCornerRadius;
  e.color = colorFrom8(cfg::kEyeColorR, cfg::kEyeColorG, cfg::kEyeColorB);
  e.glow = 1.0f;
  e.brightness = 1.0f;
  return e;
}

FaceParams symmetric(const EyeParams& e) {
  FaceParams f;
  f.left = e;
  f.right = e;
  return f;
}

struct PresetTable {
  EmotionPreset presets[kEmotionCount];

  PresetTable() {
    const EyeParams base = baseEye();

    // Neutral: relaxed rounded rectangles.
    {
      EmotionPreset& p = presets[static_cast<int>(Emotion::Neutral)];
      p.face = symmetric(base);
      p.transitionMs = cfg::kEmotionTransitionMs;
    }
    // Happy: ^ ^ arcs, slightly looking up, a bit brighter.
    {
      EyeParams e = base;
      e.width = base.width * 1.06f;
      e.height = base.height * 0.92f;
      e.radius = base.radius * 1.5f;
      e.happy = 1.0f;
      e.brightness = 1.05f;
      e.glow = 1.15f;
      EmotionPreset& p = presets[static_cast<int>(Emotion::Happy)];
      p.face = symmetric(e);
      p.face.gazeBiasY = -0.12f;
      p.transitionMs = 300;
      p.curve = ease::Curve::OutCubic;
    }
    // Sad: drooping outer lids, lowered gaze, dimmer, slower.
    {
      EyeParams e = base;
      e.height = base.height * 0.94f;
      e.upperLid = 0.30f;
      e.upperLidAngle = -0.38f;
      e.offsetY = 6.0f * cfg::kEyeScale;
      e.brightness = 0.78f;
      e.glow = 0.8f;
      EmotionPreset& p = presets[static_cast<int>(Emotion::Sad)];
      p.face = symmetric(e);
      p.face.gazeBiasY = 0.35f;
      p.face.gazeSpeed = 0.6f;
      p.face.blinkRate = 0.8f;
      p.transitionMs = 600;
    }
    // Angry: narrow eyes, inner lids sloping down, stronger glow.
    {
      EyeParams e = base;
      e.width = base.width * 1.04f;
      e.height = base.height * 0.88f;
      e.upperLid = 0.34f;
      e.upperLidAngle = 0.50f;
      e.lowerLid = 0.08f;
      e.brightness = 1.12f;
      e.glow = 1.35f;
      EmotionPreset& p = presets[static_cast<int>(Emotion::Angry)];
      p.face = symmetric(e);
      p.face.gazeBiasY = 0.05f;
      p.face.gazeSpeed = 1.3f;
      p.transitionMs = 220;
    }
    // Tired: heavy, half-closed lids, slow movement.
    {
      EyeParams e = base;
      e.upperLid = 0.48f;
      e.upperLidAngle = -0.08f;
      e.lowerLid = 0.08f;
      e.brightness = 0.75f;
      e.glow = 0.75f;
      EmotionPreset& p = presets[static_cast<int>(Emotion::Tired)];
      p.face = symmetric(e);
      p.face.gazeBiasY = 0.18f;
      p.face.gazeSpeed = 0.45f;
      p.face.blinkRate = 1.3f;
      p.transitionMs = 900;
      p.curve = ease::Curve::Smoothstep;
    }
    // Surprised: enlarged eyes, quick springy expansion.
    {
      EyeParams e = base;
      e.width = base.width * 1.12f;
      e.height = base.height * 1.12f;
      e.radius = base.radius * 1.45f;
      e.brightness = 1.12f;
      e.glow = 1.3f;
      EmotionPreset& p = presets[static_cast<int>(Emotion::Surprised)];
      p.face = symmetric(e);
      p.face.gazeBiasY = -0.08f;
      p.face.gazeSpeed = 1.4f;
      p.face.blinkRate = 0.4f;
      p.transitionMs = 260;
      p.curve = ease::Curve::Spring;
    }
    // Love: hearts, still blue but lighter and glowing.
    {
      EyeParams e = base;
      e.heart = 1.0f;
      e.width = base.width * 0.98f;
      e.color = colorFrom8(90, 185, 255);
      e.brightness = 1.08f;
      e.glow = 1.45f;
      EmotionPreset& p = presets[static_cast<int>(Emotion::Love)];
      p.face = symmetric(e);
      p.face.gazeBiasY = -0.05f;
      p.face.blinkRate = 0.6f;
      p.transitionMs = 450;
      p.curve = ease::Curve::OutCubic;
    }
    // Suspicious: asymmetric squint, sideways glance.
    {
      EyeParams l = base;
      l.upperLid = 0.44f;
      l.upperLidAngle = 0.10f;
      l.lowerLid = 0.20f;
      EyeParams r = base;
      r.upperLid = 0.20f;
      r.upperLidAngle = -0.05f;
      r.lowerLid = 0.10f;
      EmotionPreset& p = presets[static_cast<int>(Emotion::Suspicious)];
      p.face.left = l;
      p.face.right = r;
      p.face.gazeBiasX = 0.6f;
      p.face.gazeSpeed = 0.7f;
      p.face.blinkRate = 0.5f;
      p.transitionMs = 420;
    }
    // Wink: right eye closes, left eye smiles a little.
    {
      EyeParams l = base;
      l.lowerLid = 0.14f;
      l.lowerLidAngle = 0.08f;
      l.brightness = 1.05f;
      EyeParams r = base;
      r.closed = 1.0f;
      r.happy = 0.0f;
      EmotionPreset& p = presets[static_cast<int>(Emotion::Wink)];
      p.face.left = l;
      p.face.right = r;
      p.face.gazeBiasY = -0.05f;
      p.face.blinkRate = 0.0f;
      p.transitionMs = 160;
      p.curve = ease::Curve::OutCubic;
    }
    // Asleep (internal): closed, relaxed lids, a little dimmer than awake but
    // clearly visible (sleep never looks like a dark display).
    {
      EyeParams e = base;
      e.closed = 1.0f;
      e.upperLid = 0.30f;
      e.brightness = 0.80f;
      e.glow = 0.6f;
      EmotionPreset& p = presets[static_cast<int>(Emotion::Asleep)];
      p.face = symmetric(e);
      p.face.gazeBiasY = 0.25f;
      p.face.gazeSpeed = 0.3f;
      p.face.blinkRate = 0.0f;
      p.transitionMs = cfg::kFallAsleepCloseMs;
      p.curve = ease::Curve::Smoothstep;
    }
  }
};

const PresetTable& table() {
  static const PresetTable t;
  return t;
}

}  // namespace

const EmotionPreset& emotionPreset(Emotion e) {
  int i = static_cast<int>(e);
  if (i < 0 || i >= kEmotionCount) i = 0;
  return table().presets[i];
}

FaceParams emotionFace(Emotion e, float intensity) {
  intensity = ease::clamp01(intensity);
  const FaceParams& neutral = emotionPreset(Emotion::Neutral).face;
  if (intensity >= 1.0f) return emotionPreset(e).face;
  return lerpFace(neutral, emotionPreset(e).face, intensity);
}

EmotionSystem::EmotionSystem() { snapTo(Emotion::Neutral); }

void EmotionSystem::snapTo(Emotion e, float intensity) {
  target_ = e;
  intensity_ = intensity;
  to_ = emotionFace(e, intensity);
  from_ = to_;
  current_ = to_;
  elapsed_ = 0;
  duration_ = 0;
}

void EmotionSystem::setTarget(Emotion e, float intensity, int durationMs) {
  intensity = ease::clamp01(intensity);
  if (e == target_ && intensity == intensity_) return;  // already heading there
  const EmotionPreset& p = emotionPreset(e);
  from_ = current_;
  to_ = emotionFace(e, intensity);
  target_ = e;
  intensity_ = intensity;
  elapsed_ = 0;
  duration_ = durationMs >= 0 ? static_cast<uint32_t>(durationMs) : p.transitionMs;
  curve_ = p.curve;
  if (duration_ == 0) current_ = to_;
}

void EmotionSystem::update(uint32_t dtMs) {
  if (elapsed_ >= duration_) {
    current_ = to_;
    return;
  }
  elapsed_ += dtMs;
  if (elapsed_ >= duration_) {
    elapsed_ = duration_;
    current_ = to_;
    return;
  }
  float t = static_cast<float>(elapsed_) / static_cast<float>(duration_);
  current_ = lerpFace(from_, to_, ease::apply(curve_, t));
}

float EmotionSystem::progress() const {
  if (duration_ == 0) return 1.0f;
  return static_cast<float>(elapsed_) / static_cast<float>(duration_);
}

}  // namespace re
