#include "EyeRenderer.h"

#include <cmath>

#include "../common/Easing.h"
#include "EyeGeometry.h"
#include "config.h"

namespace re {

namespace {

constexpr int kTile = 8;

uint16_t backgroundColor() {
  return packRGB565(cfg::kBackgroundR, cfg::kBackgroundG, cfg::kBackgroundB);
}

// Precomputed per-eye values so the per-pixel function stays cheap.
struct EyeSdf {
  float cx, cy;
  float cosR, sinR;
  bool mirror;
  float hw, hh, r;
  float heart, heartS;
  bool hasHappy;
  float cutR, cutCy;
  bool hasUpper, hasLower;
  float upperBase, upperTan, upperCos;
  float lowerBase, lowerTan, lowerCos;

  explicit EyeSdf(const EyeFrame& e) {
    cx = e.cx;
    cy = e.cy;
    cosR = std::cos(-e.rotation);
    sinR = std::sin(-e.rotation);
    mirror = e.mirror;
    hw = e.halfW > 0.5f ? e.halfW : 0.5f;
    hh = e.halfH > 0.5f ? e.halfH : 0.5f;
    r = e.radius;
    if (r > hw) r = hw;
    if (r > hh) r = hh;
    if (r < 0.0f) r = 0.0f;
    heart = ease::clamp01(e.heart);
    heartS = geom::heartScale(hw * 2.0f);
    float happy = ease::clamp01(e.happy);
    hasHappy = happy > 0.001f;
    cutR = hw * cfg::kHappyCutRadius;
    cutCy = hh + cutR - happy * (2.0f * hh) * cfg::kHappyCutDepth;
    float h2 = 2.0f * hh + 2.0f;
    float ul = ease::clamp01(e.upperLid);
    float ll = ease::clamp01(e.lowerLid);
    hasUpper = ul > 0.001f || std::fabs(e.upperLidAngle) > 0.001f;
    hasLower = ll > 0.001f || std::fabs(e.lowerLidAngle) > 0.001f;
    upperBase = -hh - 2.0f + ul * h2;
    upperTan = std::tan(e.upperLidAngle);
    upperCos = std::cos(e.upperLidAngle);
    lowerBase = hh + 2.0f - ll * h2;
    lowerTan = std::tan(e.lowerLidAngle);
    lowerCos = std::cos(e.lowerLidAngle);
    // With an angle but no lid amount, make sure the lid starts outside the eye.
    if (ul <= 0.001f) upperBase -= std::fabs(upperTan) * hw;
    if (ll <= 0.001f) lowerBase += std::fabs(lowerTan) * hw;
  }

  float eval(float px, float py, float* localY = nullptr) const {
    float dx = px - cx, dy = py - cy;
    float lx = dx * cosR - dy * sinR;
    float ly = dx * sinR + dy * cosR;
    if (mirror) lx = -lx;
    if (localY) *localY = ly;

    float d;
    if (heart < 0.999f) {
      d = geom::sdRoundBox(lx, ly, hw, hh, r);
      if (heart > 0.001f) {
        float hd = geom::sdHeart(lx / heartS, geom::kHeartCenterY - ly / heartS) * heartS;
        d = d + (hd - d) * heart;
      }
    } else {
      d = geom::sdHeart(lx / heartS, geom::kHeartCenterY - ly / heartS) * heartS;
    }
    if (hasHappy) {
      float cut = geom::sdCircle(lx, ly - cutCy, cutR);
      if (-cut > d) d = -cut;
    }
    if (hasUpper) {
      float yl = upperBase + upperTan * lx;
      float du = (yl - ly) * upperCos;
      if (du > d) d = du;
    }
    if (hasLower) {
      float yl = lowerBase - lowerTan * lx;
      float dl = (ly - yl) * lowerCos;
      if (dl > d) d = dl;
    }
    return d;
  }
};

}  // namespace

float eyeDistance(const EyeFrame& eye, float px, float py) {
  EyeSdf s(eye);
  return s.eval(px, py);
}

Rect zzzLayout(const FrameState& fs, ZGlyph out[3]) {
  Rect bounds;
  for (int i = 0; i < 3; ++i) out[i] = ZGlyph{};
  if (fs.zzz <= 0.01f) return bounds;
  const EyeFrame& right = fs.eyes[1];
  const float startX = right.cx + 18.0f, startY = right.cy - 18.0f;
  const float endX = right.cx + 46.0f, endY = right.cy - 96.0f;
  for (int i = 0; i < 3; ++i) {
    float ph = fs.zzzPhase + static_cast<float>(i) / 3.0f;
    ph -= std::floor(ph);
    ZGlyph& g = out[i];
    g.x = ease::lerp(startX, endX, ph);
    g.y = ease::lerp(startY, endY, ph);
    g.size = cfg::kZzzSize * (0.55f + 0.65f * ph);
    g.alpha = fs.zzz * std::sin(ease::kPi * ph);
    float ext = g.size * 0.5f + 3.0f;
    Rect gr{static_cast<int>(g.x - ext), static_cast<int>(g.y - ext),
            static_cast<int>(g.x + ext) + 2, static_cast<int>(g.y + ext) + 2};
    bounds = Rect::unite(bounds, gr);
  }
  return bounds;
}

void EyeRenderer::render(Canvas& canvas, const FrameState& fs, const Rect& region) {
  stats_ = RenderStats{};
  Rect area = Rect::intersect(region, canvas.bounds());
  if (area.empty()) return;
  canvas.fillRect(area, backgroundColor());
  for (int i = 0; i < 2; ++i) {
    Rect eyeArea = Rect::intersect(fs.eyes[i].bounds, area);
    if (!eyeArea.empty()) renderEye(canvas, fs.eyes[i], eyeArea);
  }
  if (fs.zzz > 0.01f) {
    Rect za = Rect::intersect(fs.zzzBounds, area);
    if (!za.empty()) renderZzz(canvas, fs, za);
  }
  applyCircleMask(canvas, area);
}

void EyeRenderer::renderEye(Canvas& canvas, const EyeFrame& eye, const Rect& area) {
  const EyeSdf sdf(eye);
  const float glowR = cfg::kGlowRadius;
  const float glowI = eye.glow;
  const float cr = ease::clamp01(eye.color.r) * 255.0f;
  const float cg = ease::clamp01(eye.color.g) * 255.0f;
  const float cb = ease::clamp01(eye.color.b) * 255.0f;
  const float shadeRef = eye.halfH > 1.0f ? eye.halfH : 1.0f;
  const float margin = kTile * 0.70711f * 1.02f + 0.25f;
  uint16_t* px = canvas.data();
  const int stride = canvas.width();

  auto rowShade = [&](int y) {
    float t = -((y + 0.5f) - eye.cy) / shadeRef;
    t = ease::clampf(t, -1.0f, 1.0f);
    return 1.0f + cfg::kEyeShade * t;
  };

  for (int ty = area.y0; ty < area.y1; ty += kTile) {
    const int ty1 = (ty + kTile < area.y1) ? ty + kTile : area.y1;
    for (int tx = area.x0; tx < area.x1; tx += kTile) {
      const int tx1 = (tx + kTile < area.x1) ? tx + kTile : area.x1;
      const float ccx = (tx + tx1) * 0.5f, ccy = (ty + ty1) * 0.5f;
      const float dc = sdf.eval(ccx, ccy);
      if (dc > margin + glowR) {
        ++stats_.tilesSkipped;
        continue;
      }
      if (dc < -margin - 0.5f) {
        ++stats_.tilesSolid;
        for (int y = ty; y < ty1; ++y) {
          float s = rowShade(y);
          uint16_t c = packRGB565(toByte(cr * s / 255.0f), toByte(cg * s / 255.0f),
                                  toByte(cb * s / 255.0f));
          uint16_t* row = px + y * stride;
          for (int x = tx; x < tx1; ++x) row[x] = c;
        }
        continue;
      }
      ++stats_.tilesEdge;
      for (int y = ty; y < ty1; ++y) {
        const float s = rowShade(y);
        for (int x = tx; x < tx1; ++x) {
          ++stats_.pixelsEvaluated;
          float d = sdf.eval(x + 0.5f, y + 0.5f);
          if (d >= glowR) continue;
          float a = ease::clamp01(0.5f - d);
          float g = 0.0f;
          if (d > 0.0f && glowI > 0.0f) {
            float k = 1.0f - d / glowR;
            g = glowI * k * k;
          }
          float w = a * s + g * (1.0f - a);
          if (w <= 0.002f) continue;
          canvas.maxBlend(x, y, toByte(cr * w / 255.0f), toByte(cg * w / 255.0f),
                          toByte(cb * w / 255.0f));
        }
      }
    }
  }
}

void EyeRenderer::renderZzz(Canvas& canvas, const FrameState& fs, const Rect& area) {
  ZGlyph glyphs[3];
  zzzLayout(fs, glyphs);
  const EyeFrame& ref = fs.eyes[1];
  const float cr = ease::clamp01(ref.color.r) * 255.0f;
  const float cg = ease::clamp01(ref.color.g) * 255.0f;
  const float cb = ease::clamp01(ref.color.b) * 255.0f;
  for (int i = 0; i < 3; ++i) {
    const ZGlyph& g = glyphs[i];
    if (g.alpha <= 0.01f) continue;
    const float h = g.size * 0.5f;
    const float th = g.size * 0.09f + 0.6f;
    Rect gr{static_cast<int>(g.x - h - 2), static_cast<int>(g.y - h - 2),
            static_cast<int>(g.x + h + 3), static_cast<int>(g.y + h + 3)};
    gr = Rect::intersect(gr, area);
    for (int y = gr.y0; y < gr.y1; ++y) {
      for (int x = gr.x0; x < gr.x1; ++x) {
        float px = x + 0.5f - g.x, py = y + 0.5f - g.y;
        float d = geom::sdCapsule(px, py, -h, -h, h, -h, th);
        float d2 = geom::sdCapsule(px, py, h, -h, -h, h, th);
        float d3 = geom::sdCapsule(px, py, -h, h, h, h, th);
        if (d2 < d) d = d2;
        if (d3 < d) d = d3;
        float a = ease::clamp01(0.5f - d) * g.alpha;
        if (a <= 0.01f) continue;
        canvas.maxBlend(x, y, toByte(cr * a / 255.0f), toByte(cg * a / 255.0f),
                        toByte(cb * a / 255.0f));
      }
    }
  }
}

void EyeRenderer::applyCircleMask(Canvas& canvas, const Rect& region) {
  const uint16_t bg = backgroundColor();
  const float r2 = cfg::kClipRadius * cfg::kClipRadius;
  uint16_t* px = canvas.data();
  const int stride = canvas.width();
  for (int y = region.y0; y < region.y1; ++y) {
    float dy = (y + 0.5f) - cfg::kDisplayCenterY;
    uint16_t* row = px + y * stride;
    if (dy * dy >= r2) {
      for (int x = region.x0; x < region.x1; ++x) row[x] = bg;
      continue;
    }
    float half = std::sqrt(r2 - dy * dy);
    int xs = static_cast<int>(std::ceil(cfg::kDisplayCenterX - half - 0.5f));
    int xe = static_cast<int>(std::floor(cfg::kDisplayCenterX + half - 0.5f));
    for (int x = region.x0; x < region.x1 && x < xs; ++x) row[x] = bg;
    for (int x = (xe + 1 > region.x0 ? xe + 1 : region.x0); x < region.x1; ++x) row[x] = bg;
  }
}

}  // namespace re
