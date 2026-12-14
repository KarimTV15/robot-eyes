#include "Painter.h"

#include <cmath>

namespace re {

namespace {

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

inline float sdRoundRect(float px, float py, float cx, float cy, float hw, float hh, float r) {
  float qx = std::fabs(px - cx) - (hw - r);
  float qy = std::fabs(py - cy) - (hh - r);
  float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
  float outside = std::sqrt(ox * ox + oy * oy);
  float inside = qx > qy ? qx : qy;
  if (inside > 0) inside = 0;
  return outside + inside - r;
}

inline float sdSegment(float px, float py, float ax, float ay, float bx, float by) {
  float pax = px - ax, pay = py - ay, bax = bx - ax, bay = by - ay;
  float len2 = bax * bax + bay * bay;
  float h = len2 > 0 ? clampf((pax * bax + pay * bay) / len2, 0.0f, 1.0f) : 0.0f;
  float dx = pax - bax * h, dy = pay - bay * h;
  return std::sqrt(dx * dx + dy * dy);
}

constexpr float kPi = 3.14159265358979f;

}  // namespace

float Painter::fadeAt(int y) const {
  if (fadeSize_ <= 0) return 1.0f;
  float top = fadeTop_ > 0 ? static_cast<float>(y - fadeY0_) / fadeTop_ : 1.0f;
  float bot = fadeBottom_ > 0 ? static_cast<float>(fadeY1_ - 1 - y) / fadeBottom_ : 1.0f;
  float f = top < bot ? top : bot;
  f = clampf(f, 0.0f, 1.0f);
  return f * f * (3.0f - 2.0f * f);
}

void Painter::blend(int x, int y, Color color, float coverage, uint8_t alpha) {
  if (x < clip_.x0 || y < clip_.y0 || x >= clip_.x1 || y >= clip_.y1) return;
  if (cr_ > 0) {
    float dx = x + 0.5f - ccx_, dy = y + 0.5f - ccy_;
    float d = std::sqrt(dx * dx + dy * dy) - cr_;
    if (d >= 0.5f) return;
    if (d > -0.5f) coverage *= 0.5f - d;
  }
  float a = coverage * (alpha / 255.0f) * fadeAt(y);
  if (a <= 0.002f) return;
  if (a > 1.0f) a = 1.0f;
  uint16_t& p = c_.data()[y * c_.width() + x];
  uint8_t r, g, b;
  unpackRGB565(p, r, g, b);
  // Color channels are 0..1.
  const float cr = color.r * 255.0f, cg = color.g * 255.0f, cb = color.b * 255.0f;
  p = packRGB565(static_cast<uint8_t>(r + (cr - r) * a + 0.5f), static_cast<uint8_t>(g + (cg - g) * a + 0.5f),
                 static_cast<uint8_t>(b + (cb - b) * a + 0.5f));
}

template <typename Sdf>
void Painter::fillSdf(int x0, int y0, int x1, int y1, Color color, uint8_t alpha, Sdf sdf) {
  if (x0 < clip_.x0) x0 = clip_.x0;
  if (y0 < clip_.y0) y0 = clip_.y0;
  if (x1 > clip_.x1) x1 = clip_.x1;
  if (y1 > clip_.y1) y1 = clip_.y1;
  for (int y = y0; y < y1; ++y) {
    if (fadeSize_ > 0 && fadeAt(y) <= 0.0f) continue;
    for (int x = x0; x < x1; ++x) {
      float d = sdf(x + 0.5f, y + 0.5f);
      if (d >= 0.5f) continue;
      float cov = d <= -0.5f ? 1.0f : 0.5f - d;
      blend(x, y, color, cov, alpha);
    }
  }
}

void Painter::fillRect(const Rect& r, Color color, uint8_t alpha) {
  Rect rr = Rect::intersect(r, clip_);
  for (int y = rr.y0; y < rr.y1; ++y)
    for (int x = rr.x0; x < rr.x1; ++x) blend(x, y, color, 1.0f, alpha);
}

void Painter::fillRoundRect(float x, float y, float w, float h, float radius, Color color, uint8_t alpha) {
  const float hw = w * 0.5f, hh = h * 0.5f, cx = x + hw, cy = y + hh;
  const float r = radius < hw ? (radius < hh ? radius : hh) : (hw < hh ? hw : hh);
  fillSdf(static_cast<int>(std::floor(x)) - 1, static_cast<int>(std::floor(y)) - 1, static_cast<int>(std::ceil(x + w)) + 1,
          static_cast<int>(std::ceil(y + h)) + 1, color, alpha,
          [=](float px, float py) { return sdRoundRect(px, py, cx, cy, hw, hh, r); });
}

void Painter::strokeRoundRect(float x, float y, float w, float h, float radius, float thickness, Color color,
                              uint8_t alpha) {
  const float hw = w * 0.5f, hh = h * 0.5f, cx = x + hw, cy = y + hh;
  const float r = radius < hw ? (radius < hh ? radius : hh) : (hw < hh ? hw : hh);
  const float t = thickness * 0.5f;
  fillSdf(static_cast<int>(std::floor(x - t)) - 1, static_cast<int>(std::floor(y - t)) - 1,
          static_cast<int>(std::ceil(x + w + t)) + 1, static_cast<int>(std::ceil(y + h + t)) + 1, color, alpha,
          [=](float px, float py) { return std::fabs(sdRoundRect(px, py, cx, cy, hw, hh, r)) - t; });
}

void Painter::fillCircle(float cx, float cy, float r, Color color, uint8_t alpha) {
  fillSdf(static_cast<int>(cx - r) - 1, static_cast<int>(cy - r) - 1, static_cast<int>(cx + r) + 2,
          static_cast<int>(cy + r) + 2, color, alpha, [=](float px, float py) {
            float dx = px - cx, dy = py - cy;
            return std::sqrt(dx * dx + dy * dy) - r;
          });
}

void Painter::strokeCircle(float cx, float cy, float r, float thickness, Color color, uint8_t alpha) {
  const float t = thickness * 0.5f;
  fillSdf(static_cast<int>(cx - r - t) - 1, static_cast<int>(cy - r - t) - 1, static_cast<int>(cx + r + t) + 2,
          static_cast<int>(cy + r + t) + 2, color, alpha, [=](float px, float py) {
            float dx = px - cx, dy = py - cy;
            return std::fabs(std::sqrt(dx * dx + dy * dy) - r) - t;
          });
}

void Painter::line(float x0, float y0, float x1, float y1, float thickness, Color color, uint8_t alpha) {
  const float t = thickness * 0.5f;
  const float minx = (x0 < x1 ? x0 : x1) - t, maxx = (x0 > x1 ? x0 : x1) + t;
  const float miny = (y0 < y1 ? y0 : y1) - t, maxy = (y0 > y1 ? y0 : y1) + t;
  fillSdf(static_cast<int>(minx) - 1, static_cast<int>(miny) - 1, static_cast<int>(maxx) + 2,
          static_cast<int>(maxy) + 2, color, alpha,
          [=](float px, float py) { return sdSegment(px, py, x0, y0, x1, y1) - t; });
}

void Painter::arc(float cx, float cy, float r, float a0, float a1, float thickness, Color color, uint8_t alpha) {
  if (a1 < a0) {
    float t = a0;
    a0 = a1;
    a1 = t;
  }
  const float t = thickness * 0.5f;
  const float ax = cx + r * std::cos(a0), ay = cy + r * std::sin(a0);
  const float bx = cx + r * std::cos(a1), by = cy + r * std::sin(a1);
  const float mid = (a0 + a1) * 0.5f, half = (a1 - a0) * 0.5f;
  // Bounding box of the arc (conservative: sample the angle range).
  float minx = cx + r, maxx = cx - r, miny = cy + r, maxy = cy - r;
  for (int i = 0; i <= 16; ++i) {
    float a = a0 + (a1 - a0) * i / 16.0f;
    float px = cx + r * std::cos(a), py = cy + r * std::sin(a);
    if (px < minx) minx = px;
    if (px > maxx) maxx = px;
    if (py < miny) miny = py;
    if (py > maxy) maxy = py;
  }
  fillSdf(static_cast<int>(minx - t) - 1, static_cast<int>(miny - t) - 1, static_cast<int>(maxx + t) + 2,
          static_cast<int>(maxy + t) + 2, color, alpha, [=](float px, float py) {
            float dx = px - cx, dy = py - cy;
            float a = std::atan2(dy, dx);
            float da = a - mid;
            while (da > kPi) da -= 2 * kPi;
            while (da < -kPi) da += 2 * kPi;
            if (std::fabs(da) <= half) return std::fabs(std::sqrt(dx * dx + dy * dy) - r) - t;
            float d0 = std::sqrt((px - ax) * (px - ax) + (py - ay) * (py - ay));
            float d1 = std::sqrt((px - bx) * (px - bx) + (py - by) * (py - by));
            return (d0 < d1 ? d0 : d1) - t;
          });
}

}  // namespace re
