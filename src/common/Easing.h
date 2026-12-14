// Interpolation and easing helpers. All functions are frame-rate independent
// and take normalized time t in [0, 1] unless stated otherwise.
#pragma once

#include <cmath>

namespace re {
namespace ease {

constexpr float kPi = 3.14159265358979f;

inline float clamp01(float t) { return t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t); }
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }

// Hermite smoothstep between edges e0 and e1.
inline float smoothstep(float e0, float e1, float x) {
  float t = clamp01((x - e0) / (e1 - e0));
  return t * t * (3.0f - 2.0f * t);
}
inline float smoothstep01(float t) {
  t = clamp01(t);
  return t * t * (3.0f - 2.0f * t);
}

inline float easeInCubic(float t) {
  t = clamp01(t);
  return t * t * t;
}
inline float easeOutCubic(float t) {
  t = 1.0f - clamp01(t);
  return 1.0f - t * t * t;
}
inline float easeInOutCubic(float t) {
  t = clamp01(t);
  if (t < 0.5f) return 4.0f * t * t * t;
  float f = -2.0f * t + 2.0f;
  return 1.0f - f * f * f * 0.5f;
}

// Spring-like ease with a small overshoot that settles at 1.
// damping: higher = less bounce. frequency: oscillations over [0,1].
inline float springOut(float t, float damping = 6.0f, float frequency = 1.6f) {
  t = clamp01(t);
  if (t >= 1.0f) return 1.0f;
  float decay = std::exp(-damping * t);
  return 1.0f - decay * std::cos(2.0f * kPi * frequency * t);
}

enum class Curve : unsigned char { Linear, Smoothstep, InCubic, OutCubic, InOutCubic, Spring };

inline float apply(Curve c, float t) {
  switch (c) {
    case Curve::Linear: return clamp01(t);
    case Curve::Smoothstep: return smoothstep01(t);
    case Curve::InCubic: return easeInCubic(t);
    case Curve::OutCubic: return easeOutCubic(t);
    case Curve::InOutCubic: return easeInOutCubic(t);
    case Curve::Spring: return springOut(t);
  }
  return clamp01(t);
}

// Critically damped spring toward a moving target ("smooth damp").
// Stable for any time step; retargeting never causes a jump.
struct SmoothDamp {
  float value = 0.0f;
  float velocity = 0.0f;

  void reset(float v) {
    value = v;
    velocity = 0.0f;
  }

  // smoothTime: approximate time (seconds) to reach the target.
  void update(float target, float smoothTime, float dtSeconds) {
    if (dtSeconds <= 0.0f) return;
    if (smoothTime < 0.0001f) smoothTime = 0.0001f;
    float omega = 2.0f / smoothTime;
    float x = omega * dtSeconds;
    float decay = 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);
    float change = value - target;
    float temp = (velocity + omega * change) * dtSeconds;
    velocity = (velocity - omega * temp) * decay;
    value = target + (change + temp) * decay;
  }
};

}  // namespace ease
}  // namespace re
