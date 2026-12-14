#include "EyeShape.h"

#include <cmath>

#include "../common/Easing.h"
#include "EyeGeometry.h"
#include "config.h"

namespace re {

EyeParams lerpEye(const EyeParams& a, const EyeParams& b, float t) {
  using ease::lerp;
  EyeParams r;
  r.offsetX = lerp(a.offsetX, b.offsetX, t);
  r.offsetY = lerp(a.offsetY, b.offsetY, t);
  r.width = lerp(a.width, b.width, t);
  r.height = lerp(a.height, b.height, t);
  r.radius = lerp(a.radius, b.radius, t);
  r.upperLid = lerp(a.upperLid, b.upperLid, t);
  r.upperLidAngle = lerp(a.upperLidAngle, b.upperLidAngle, t);
  r.lowerLid = lerp(a.lowerLid, b.lowerLid, t);
  r.lowerLidAngle = lerp(a.lowerLidAngle, b.lowerLidAngle, t);
  r.happy = lerp(a.happy, b.happy, t);
  r.heart = lerp(a.heart, b.heart, t);
  r.rotation = lerp(a.rotation, b.rotation, t);
  r.closed = lerp(a.closed, b.closed, t);
  r.scale = lerp(a.scale, b.scale, t);
  r.color.r = lerp(a.color.r, b.color.r, t);
  r.color.g = lerp(a.color.g, b.color.g, t);
  r.color.b = lerp(a.color.b, b.color.b, t);
  r.glow = lerp(a.glow, b.glow, t);
  r.brightness = lerp(a.brightness, b.brightness, t);
  return r;
}

FaceParams lerpFace(const FaceParams& a, const FaceParams& b, float t) {
  using ease::lerp;
  FaceParams r;
  r.left = lerpEye(a.left, b.left, t);
  r.right = lerpEye(a.right, b.right, t);
  r.gazeBiasX = lerp(a.gazeBiasX, b.gazeBiasX, t);
  r.gazeBiasY = lerp(a.gazeBiasY, b.gazeBiasY, t);
  r.gazeSpeed = lerp(a.gazeSpeed, b.gazeSpeed, t);
  r.blinkRate = lerp(a.blinkRate, b.blinkRate, t);
  return r;
}

namespace {

// Local half extents of the union of the rounded rect and the heart.
void localExtents(const EyeFrame& e, float& hx, float& hyTop, float& hyBottom) {
  hx = e.halfW;
  hyTop = e.halfH;
  hyBottom = e.halfH;
  if (e.heart > 0.001f) {
    float s = geom::heartScale(e.halfW * 2.0f);
    float heartHalfW = geom::kHeartHalfWidth * s;
    float top = (geom::kHeartTop - geom::kHeartCenterY) * s;
    float bottom = geom::kHeartCenterY * s;
    if (heartHalfW > hx) hx = heartHalfW;
    if (top > hyTop) hyTop = top;
    if (bottom > hyBottom) hyBottom = bottom;
  }
}

}  // namespace

Rect computeEyeBounds(const EyeFrame& e) {
  float hx, hyTop, hyBottom;
  localExtents(e, hx, hyTop, hyBottom);
  float hy = hyTop > hyBottom ? hyTop : hyBottom;
  float c = std::fabs(std::cos(e.rotation));
  float s = std::fabs(std::sin(e.rotation));
  float ex = c * hx + s * hy + cfg::kGlowRadius + 2.0f;
  float ey = s * hx + c * hy + cfg::kGlowRadius + 2.0f;
  Rect r;
  r.x0 = static_cast<int>(std::floor(e.cx - ex));
  r.y0 = static_cast<int>(std::floor(e.cy - ey));
  r.x1 = static_cast<int>(std::ceil(e.cx + ex)) + 1;
  r.y1 = static_cast<int>(std::ceil(e.cy + ey)) + 1;
  return r;
}

float eyeMaxRadius(const EyeFrame& e, float centerX, float centerY) {
  const float rot = e.rotation;
  const float cs = std::cos(rot), sn = std::sin(rot);
  float best = 0.0f;
  auto consider = [&](float lx, float ly, float extra) {
    float rx = e.mirror ? -lx : lx;
    float sx = e.cx + rx * cs - ly * sn;
    float sy = e.cy + rx * sn + ly * cs;
    float dx = sx - centerX, dy = sy - centerY;
    float d = std::sqrt(dx * dx + dy * dy) + extra;
    if (d > best) best = d;
  };
  if (e.heart < 0.999f) {
    float r = e.radius;
    if (r > e.halfW) r = e.halfW;
    if (r > e.halfH) r = e.halfH;
    float ix = e.halfW - r, iy = e.halfH - r;
    consider(ix, iy, r);
    consider(-ix, iy, r);
    consider(ix, -iy, r);
    consider(-ix, -iy, r);
  }
  if (e.heart > 0.001f) {
    float s = geom::heartScale(e.halfW * 2.0f);
    float lobeY = (geom::kHeartCenterY - geom::kHeartLobeY) * s;
    float lobeR = geom::kHeartLobeRadius * s;
    consider(geom::kHeartLobeX * s, lobeY, lobeR);
    consider(-geom::kHeartLobeX * s, lobeY, lobeR);
    consider(0.0f, geom::kHeartCenterY * s, 0.0f);
  }
  return best + cfg::kGlowRadius + 1.0f;
}

}  // namespace re
