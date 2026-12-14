// Signed distance functions used to draw the eyes procedurally.
// Negative = inside, positive = outside, units = pixels.
#pragma once

#include <cmath>

namespace re {
namespace geom {

// Heart in "heart space": tip at (0,0), y up, lobes at (+-0.25, 0.75).
constexpr float kHeartLobeX = 0.25f;
constexpr float kHeartLobeY = 0.75f;
constexpr float kHeartLobeRadius = 0.35355339f;  // sqrt(2)/4
constexpr float kHeartHalfWidth = 0.60355339f;   // lobe x + radius
constexpr float kHeartTop = 1.10355339f;         // lobe y + radius
constexpr float kHeartCenterY = 0.55f;           // vertical center used for placement
constexpr float kHeartWidthFactor = 1.12f;       // heart is a bit wider than the eye

inline float heartScale(float eyeWidth) {
  return eyeWidth * kHeartWidthFactor / (2.0f * kHeartHalfWidth);
}

inline float sdRoundBox(float px, float py, float hw, float hh, float r) {
  float qx = std::fabs(px) - hw + r;
  float qy = std::fabs(py) - hh + r;
  // Outside a corner the distance is Euclidean; beside a straight edge it is
  // just the overshoot (no square root: this runs for every edge pixel).
  if (qx > 0.0f && qy > 0.0f) return std::sqrt(qx * qx + qy * qy) - r;
  const float m = qx > qy ? qx : qy;
  return m - r;
}

// Exact heart distance (heart space units), after Inigo Quilez' formulation.
inline float sdHeart(float x, float y) {
  x = std::fabs(x);
  if (y + x > 1.0f) {
    float dx = x - kHeartLobeX, dy = y - kHeartLobeY;
    return std::sqrt(dx * dx + dy * dy) - kHeartLobeRadius;
  }
  float d1x = x, d1y = y - 1.0f;
  float d1 = d1x * d1x + d1y * d1y;
  float m = 0.5f * ((x + y) > 0.0f ? (x + y) : 0.0f);
  float d2x = x - m, d2y = y - m;
  float d2 = d2x * d2x + d2y * d2y;
  float d = std::sqrt(d1 < d2 ? d1 : d2);
  return (x - y) < 0.0f ? -d : d;
}

inline float sdCircle(float px, float py, float r) { return std::sqrt(px * px + py * py) - r; }

// Distance to a line segment a-b minus half thickness (capsule).
inline float sdCapsule(float px, float py, float ax, float ay, float bx, float by, float r) {
  float pax = px - ax, pay = py - ay, bax = bx - ax, bay = by - ay;
  float denom = bax * bax + bay * bay;
  float h = denom > 0.0f ? (pax * bax + pay * bay) / denom : 0.0f;
  h = h < 0.0f ? 0.0f : (h > 1.0f ? 1.0f : h);
  float dx = pax - bax * h, dy = pay - bay * h;
  return std::sqrt(dx * dx + dy * dy) - r;
}

}  // namespace geom
}  // namespace re
