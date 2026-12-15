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
  Row r;
  if (!rowSetup(y, alpha, r)) return;
  put(x, y, r, ink(color), coverage);
}

void Painter::image565(int x0, int y0, int w, int h, const uint16_t* px, float radius) {
  if (!px || w <= 0 || h <= 0) return;
  const float rad = radius < 0.0f ? 0.0f : radius;
  for (int j = 0; j < h; ++j) {
    const int y = y0 + j;
    if (y < clip_.y0 || y >= clip_.y1) continue;
    const uint16_t* src = px + j * w;
    // Vertical distance into a corner band (0 outside the bands).
    const float cy = static_cast<float>(j) + 0.5f;
    float dy = 0.0f;
    if (cy < rad) dy = rad - cy;
    else if (cy > static_cast<float>(h) - rad) dy = cy - (static_cast<float>(h) - rad);
    for (int i = 0; i < w; ++i) {
      const int x = x0 + i;
      if (x < clip_.x0 || x >= clip_.x1) continue;
      float cov = 1.0f;
      if (dy > 0.0f) {
        const float cx = static_cast<float>(i) + 0.5f;
        float dx = 0.0f;
        if (cx < rad) dx = rad - cx;
        else if (cx > static_cast<float>(w) - rad) dx = cx - (static_cast<float>(w) - rad);
        if (dx > 0.0f) {
          const float d = std::sqrt(dx * dx + dy * dy) - rad;  // > 0 outside
          cov = 0.5f - d;
          if (cov <= 0.0f) continue;
          if (cov > 1.0f) cov = 1.0f;
        }
      }
      if (cov >= 1.0f) {
        c_.set(x, y, src[i]);
      } else {
        uint8_t r, g, b;
        unpackRGB565(src[i], r, g, b);
        blend(x, y, colorFrom8(r, g, b), cov, 255);
      }
    }
  }
}

Painter::Ink Painter::ink(Color c) {
  Ink k;
  k.r = toByte(c.r);
  k.g = toByte(c.g);
  k.b = toByte(c.b);
  k.packed = packRGB565(static_cast<uint8_t>(k.r), static_cast<uint8_t>(k.g), static_cast<uint8_t>(k.b));
  return k;
}

bool Painter::rowSetup(int y, uint8_t alpha, Row& r) const {
  r.a = static_cast<float>(alpha) * (1.0f / 255.0f);
  if (fadeSize_ > 0) r.a *= fadeAt(y);
  if (r.a <= 0.002f) return false;
  r.clip = cr_ > 0.0f;
  r.in0 = -1e9f;
  r.in1 = 1e9f;
  r.dy2 = 0.0f;
  if (r.clip) {
    const float dy = static_cast<float>(y) + 0.5f - ccy_;
    r.dy2 = dy * dy;
    const float ro = cr_ + 0.5f;
    if (r.dy2 >= ro * ro) return false;
    const float ri = cr_ - 0.5f;
    if (ri > 0.0f && r.dy2 < ri * ri) {
      const float w = std::sqrt(ri * ri - r.dy2);
      r.in0 = ccx_ - w;
      r.in1 = ccx_ + w;
    } else {
      r.in0 = 1e9f;  // no fully covered pixel in this row
      r.in1 = -1e9f;
    }
  }
  return true;
}

inline void Painter::put(int x, int y, const Row& r, const Ink& k, float coverage) {
  float a = coverage * r.a;
  if (r.clip) {
    const float px = static_cast<float>(x) + 0.5f;
    if (px < r.in0 || px > r.in1) {
      const float dx = px - ccx_;
      const float d = std::sqrt(dx * dx + r.dy2) - cr_;
      if (d >= 0.5f) return;
      if (d > -0.5f) a *= 0.5f - d;
    }
  }
  if (a <= 0.002f) return;
  uint16_t& p = c_.data()[y * c_.width() + x];
  if (a >= 0.998f) {
    p = k.packed;
    return;
  }
  const int ai = static_cast<int>(a * 256.0f + 0.5f);
  uint8_t dr, dg, db;
  unpackRGB565(p, dr, dg, db);
  p = packRGB565(static_cast<uint8_t>(dr + (((k.r - dr) * ai + 128) >> 8)),
                 static_cast<uint8_t>(dg + (((k.g - dg) * ai + 128) >> 8)),
                 static_cast<uint8_t>(db + (((k.b - db) * ai + 128) >> 8)));
}

void Painter::fillSpan(int x0, int x1, int y, const Row& r, const Ink& k) {
  if (x0 < clip_.x0) x0 = clip_.x0;
  if (x1 >= clip_.x1) x1 = clip_.x1 - 1;
  if (x1 < x0) return;
  // Pixels fully inside the circular clip: no per-pixel clip test.
  int f0 = x0, f1 = x1;
  if (r.clip) {
    f0 = static_cast<int>(std::ceil(r.in0 - 0.5f));
    f1 = static_cast<int>(std::floor(r.in1 - 0.5f));
    if (f0 < x0) f0 = x0;
    if (f1 > x1) f1 = x1;
  }
  if (f1 < f0) {
    for (int x = x0; x <= x1; ++x) put(x, y, r, k, 1.0f);
    return;
  }
  for (int x = x0; x < f0; ++x) put(x, y, r, k, 1.0f);
  for (int x = f1 + 1; x <= x1; ++x) put(x, y, r, k, 1.0f);
  uint16_t* row = c_.data() + y * c_.width();
  if (r.a >= 0.998f) {
    for (int x = f0; x <= f1; ++x) row[x] = k.packed;
    return;
  }
  const int ai = static_cast<int>(r.a * 256.0f + 0.5f);
  for (int x = f0; x <= f1; ++x) {
    uint8_t dr, dg, db;
    unpackRGB565(row[x], dr, dg, db);
    row[x] = packRGB565(static_cast<uint8_t>(dr + (((k.r - dr) * ai + 128) >> 8)),
                        static_cast<uint8_t>(dg + (((k.g - dg) * ai + 128) >> 8)),
                        static_cast<uint8_t>(db + (((k.b - db) * ai + 128) >> 8)));
  }
}

template <typename Sdf>
void Painter::fillSdf(int x0, int y0, int x1, int y1, Color color, uint8_t alpha, Sdf sdf) {
  if (x0 < clip_.x0) x0 = clip_.x0;
  if (y0 < clip_.y0) y0 = clip_.y0;
  if (x1 > clip_.x1) x1 = clip_.x1;
  if (y1 > clip_.y1) y1 = clip_.y1;
  const Ink k = ink(color);
  Row r;
  for (int y = y0; y < y1; ++y) {
    if (!rowSetup(y, alpha, r)) continue;
    const float py = static_cast<float>(y) + 0.5f;
    for (int x = x0; x < x1; ++x) {
      const float d = sdf(static_cast<float>(x) + 0.5f, py);
      if (d >= 0.5f) continue;
      put(x, y, r, k, d <= -0.5f ? 1.0f : 0.5f - d);
    }
  }
}

template <typename Sdf>
void Painter::fillConvex(int x0, int y0, int x1, int y1, Color color, uint8_t alpha, Sdf sdf) {
  if (x0 < clip_.x0) x0 = clip_.x0;
  if (y0 < clip_.y0) y0 = clip_.y0;
  if (x1 > clip_.x1) x1 = clip_.x1;
  if (y1 > clip_.y1) y1 = clip_.y1;
  const Ink k = ink(color);
  Row r;
  for (int y = y0; y < y1; ++y) {
    if (!rowSetup(y, alpha, r)) continue;
    const float py = static_cast<float>(y) + 0.5f;
    // From the left until the first fully covered pixel...
    int xl = x0;
    for (; xl < x1; ++xl) {
      const float d = sdf(static_cast<float>(xl) + 0.5f, py);
      if (d <= -0.5f) break;
      if (d < 0.5f) put(xl, y, r, k, 0.5f - d);
    }
    if (xl >= x1) continue;  // only edge pixels in this row
    // ...and from the right; a convex shape is solid in between.
    int xr = x1 - 1;
    for (; xr > xl; --xr) {
      const float d = sdf(static_cast<float>(xr) + 0.5f, py);
      if (d <= -0.5f) break;
      if (d < 0.5f) put(xr, y, r, k, 0.5f - d);
    }
    fillSpan(xl, xr, y, r, k);
  }
}

void Painter::fillRect(const Rect& rect, Color color, uint8_t alpha) {
  const Rect rr = Rect::intersect(rect, clip_);
  const Ink k = ink(color);
  Row r;
  for (int y = rr.y0; y < rr.y1; ++y)
    if (rowSetup(y, alpha, r)) fillSpan(rr.x0, rr.x1 - 1, y, r, k);
}

void Painter::fillRoundRect(float x, float y, float w, float h, float radius, Color color, uint8_t alpha) {
  const float hw = w * 0.5f, hh = h * 0.5f, cx = x + hw, cy = y + hh;
  const float r = radius < hw ? (radius < hh ? radius : hh) : (hw < hh ? hw : hh);
  fillConvex(static_cast<int>(std::floor(x)) - 1, static_cast<int>(std::floor(y)) - 1,
             static_cast<int>(std::ceil(x + w)) + 1, static_cast<int>(std::ceil(y + h)) + 1, color, alpha,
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
  fillConvex(static_cast<int>(cx - r) - 1, static_cast<int>(cy - r) - 1, static_cast<int>(cx + r) + 2,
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

void Painter::fillTriangle(float ax, float ay, float bx, float by, float cx, float cy, Color color, uint8_t alpha) {
  struct Edge {
    float nx, ny, c;
  };
  auto edge = [](float x0, float y0, float x1, float y1) {
    float nx = y1 - y0, ny = -(x1 - x0);
    const float len = std::sqrt(nx * nx + ny * ny);
    nx /= len;
    ny /= len;
    return Edge{-nx, -ny, nx * x0 + ny * y0};  // outward normal, inside < 0
  };
  Edge e0 = edge(ax, ay, bx, by), e1 = edge(bx, by, cx, cy), e2 = edge(cx, cy, ax, ay);
  // Inside must be negative: check at the centroid, flip for the other winding.
  const float gx = (ax + bx + cx) / 3.0f, gy = (ay + by + cy) / 3.0f;
  if (e0.nx * gx + e0.ny * gy + e0.c > 0.0f) {
    Edge* all[3] = {&e0, &e1, &e2};
    for (Edge* e : all) {
      e->nx = -e->nx;
      e->ny = -e->ny;
      e->c = -e->c;
    }
  }
  const float minx = std::fmin(ax, std::fmin(bx, cx)), maxx = std::fmax(ax, std::fmax(bx, cx));
  const float miny = std::fmin(ay, std::fmin(by, cy)), maxy = std::fmax(ay, std::fmax(by, cy));
  fillConvex(static_cast<int>(minx) - 1, static_cast<int>(miny) - 1, static_cast<int>(maxx) + 2,
             static_cast<int>(maxy) + 2, color, alpha, [=](float px, float py) {
               const float d0 = e0.nx * px + e0.ny * py + e0.c;
               const float d1 = e1.nx * px + e1.ny * py + e1.c;
               const float d2 = e2.nx * px + e2.ny * py + e2.c;
               return std::fmax(d0, std::fmax(d1, d2));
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
