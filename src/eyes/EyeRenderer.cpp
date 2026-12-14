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
  const Rect a0 = Rect::intersect(fs.eyes[0].bounds, area);
  const Rect a1 = Rect::intersect(fs.eyes[1].bounds, area);
  for (Scratch& sc : scratch_) sc.stats = RenderStats{};
  // Disjoint areas never write the same pixel, so both cores can draw at once.
  const bool parallel = worker_ && !a0.empty() && !a1.empty() && Rect::intersect(a0, a1).empty();
  if (parallel) {
    EyeJob job{this, &canvas, &fs.eyes[0], a0, &scratch_[0]};
    worker_->start(&EyeRenderer::runEyeJob, &job);
    renderEye(canvas, fs.eyes[1], a1, scratch_[1]);
    worker_->wait();
  } else {
    if (!a0.empty()) renderEye(canvas, fs.eyes[0], a0, scratch_[0]);
    if (!a1.empty()) renderEye(canvas, fs.eyes[1], a1, scratch_[1]);
  }
  for (const Scratch& sc : scratch_) {
    stats_.tilesSolid += sc.stats.tilesSolid;
    stats_.tilesEdge += sc.stats.tilesEdge;
    stats_.tilesSkipped += sc.stats.tilesSkipped;
    stats_.pixelsEvaluated += sc.stats.pixelsEvaluated;
  }
  if (fs.zzz > 0.01f) {
    Rect za = Rect::intersect(fs.zzzBounds, area);
    if (!za.empty()) renderZzz(canvas, fs, za);
  }
  applyCircleMask(canvas, area);
}

void EyeRenderer::runEyeJob(void* ctx) {
  auto* job = static_cast<EyeJob*>(ctx);
  job->self->renderEye(*job->canvas, *job->eye, job->area, *job->scratch);
}

void EyeRenderer::renderEye(Canvas& canvas, const EyeFrame& eye, const Rect& area, Scratch& sc) {
  RenderStats& stats = sc.stats;
  const EyeSdf sdf(eye);
  const float glowR = cfg::kGlowRadius;
  const float invGlowR = 1.0f / glowR;
  const float glowI = eye.glow;
  // Channel intensities 0..1: the per-pixel colour is channel * weight.
  const float cr = ease::clamp01(eye.color.r);
  const float cg = ease::clamp01(eye.color.g);
  const float cb = ease::clamp01(eye.color.b);
  const float invShadeRef = 1.0f / (eye.halfH > 1.0f ? eye.halfH : 1.0f);
  uint16_t* px = canvas.data();
  const int stride = canvas.width();
  // Hot loops below: no divisions and no bounds checks; render() only passes
  // areas already clipped to the canvas.

  // Edge and glow colours come from a table indexed by the quantized weight
  // (at most 1 of 255 per channel off, invisible after RGB565). Weights reach
  // 1 + kEyeShade at most.
  constexpr float kWeightMax = 1.0f + cfg::kEyeShade;
  constexpr float kLutScale = 255.0f / kWeightMax;
  for (int i = 0; i < 256; ++i) {
    const float w = static_cast<float>(i) / kLutScale;
    sc.lut[i] = packRGB565(toByte(cr * w), toByte(cg * w), toByte(cb * w));
  }
  // Fully covered pixels use the exact row colour (vertical shading).
  const int rows = area.height();
  for (int i = 0; i < rows && i < kMaxRows; ++i) {
    float tt = -((area.y0 + i + 0.5f) - eye.cy) * invShadeRef;
    tt = ease::clampf(tt, -1.0f, 1.0f);
    sc.shade[i] = 1.0f + cfg::kEyeShade * tt;
    sc.solid[i] = packRGB565(toByte(cr * sc.shade[i]), toByte(cg * sc.shade[i]), toByte(cb * sc.shade[i]));
  }
  if (rows > kMaxRows) return;  // taller than the screen: cannot happen

  auto fillSolid = [&](int x0, int y0, int x1, int y1) {
    for (int y = y0; y < y1; ++y) {
      const uint16_t c = sc.solid[y - area.y0];
      uint16_t* row = px + y * stride;
      for (int x = x0; x < x1; ++x) row[x] = c;
    }
  };
  auto shadePixels = [&](int x0, int y0, int x1, int y1) {
    for (int y = y0; y < y1; ++y) {
      const float s = sc.shade[y - area.y0];
      const uint16_t solid = sc.solid[y - area.y0];
      uint16_t* row = px + y * stride;
      for (int x = x0; x < x1; ++x) {
        ++stats.pixelsEvaluated;
        const float d = sdf.eval(x + 0.5f, y + 0.5f);
        if (d >= glowR) continue;
        if (d <= -0.5f) {  // fully covered
          row[x] = maxRGB565(row[x], solid);
          continue;
        }
        const float a = ease::clamp01(0.5f - d);
        float g = 0.0f;
        if (d > 0.0f && glowI > 0.0f) {
          const float k = 1.0f - d * invGlowR;
          g = glowI * k * k;
        }
        const float w = a * s + g * (1.0f - a);
        int idx = static_cast<int>(w * kLutScale + 0.5f);
        if (idx <= 0) continue;
        if (idx > 255) idx = 255;
        row[x] = maxRGB565(row[x], sc.lut[idx]);
      }
    }
  };

  // Coarse 8x8 tiles; edge tiles are split once more into 4x4 sub-tiles so
  // fewer pixels need the full distance evaluation.
  constexpr int kSub = kTile / 2;
  const float margin = kTile * 0.70711f * 1.02f + 0.25f;
  const float subMargin = kSub * 0.70711f * 1.02f + 0.25f;
  for (int ty = area.y0; ty < area.y1; ty += kTile) {
    const int ty1 = (ty + kTile < area.y1) ? ty + kTile : area.y1;
    for (int tx = area.x0; tx < area.x1; tx += kTile) {
      const int tx1 = (tx + kTile < area.x1) ? tx + kTile : area.x1;
      const float dc = sdf.eval((tx + tx1) * 0.5f, (ty + ty1) * 0.5f);
      if (dc > margin + glowR) {
        ++stats.tilesSkipped;
        continue;
      }
      if (dc < -margin - 0.5f) {
        ++stats.tilesSolid;
        fillSolid(tx, ty, tx1, ty1);
        continue;
      }
      ++stats.tilesEdge;
      for (int sy = ty; sy < ty1; sy += kSub) {
        const int sy1 = (sy + kSub < ty1) ? sy + kSub : ty1;
        for (int sx = tx; sx < tx1; sx += kSub) {
          const int sx1 = (sx + kSub < tx1) ? sx + kSub : tx1;
          const float ds = sdf.eval((sx + sx1) * 0.5f, (sy + sy1) * 0.5f);
          if (ds > subMargin + glowR) continue;
          if (ds < -subMargin - 0.5f) {
            fillSolid(sx, sy, sx1, sy1);
            continue;
          }
          shadePixels(sx, sy, sx1, sy1);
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
