#include "Theme.h"

#include <cmath>

namespace re {
namespace ui {

void centerText(Canvas& c, const Font& f, int baseline, const char* text, Color color, uint8_t alpha, int tracking) {
  const int w = f.measure(text, tracking);
  f.draw(c, static_cast<int>(kCx) - w / 2, baseline, text, color, alpha, c.bounds(), tracking);
}

void centerTextFit(Canvas& c, const Font& f, int baseline, const char* text, int maxWidth, Color color,
                   uint8_t alpha) {
  char buf[160];
  f.ellipsize(text, maxWidth, buf, sizeof(buf));
  centerText(c, f, baseline, buf, color, alpha);
}

void drawCheck(Painter& p, float cx, float cy, float s, float thickness, Color color, uint8_t alpha) {
  p.line(cx - 0.42f * s, cy + 0.02f * s, cx - 0.12f * s, cy + 0.32f * s, thickness, color, alpha);
  p.line(cx - 0.12f * s, cy + 0.32f * s, cx + 0.45f * s, cy - 0.30f * s, thickness, color, alpha);
}

const char* sectionTitle(Section s) {
  switch (s) {
    case Section::Music: return "Musik";
    case Section::Tasks: return "Aufgaben";
    case Section::Bluetooth: return "Bluetooth";
    case Section::Device: return "Gerät";
  }
  return "";
}

void drawSectionIcon(Painter& p, Section s, float cx, float cy, float r, Color col, uint8_t a) {
  const float t = r * 0.16f > 1.6f ? r * 0.16f : 1.6f;  // stroke width
  switch (s) {
    case Section::Music: {
      // Two beamed eighth notes.
      const float hx0 = cx - r * 0.42f, hx1 = cx + r * 0.40f;
      const float hy0 = cy + r * 0.55f, hy1 = cy + r * 0.40f;
      const float hr = r * 0.26f;
      p.fillCircle(hx0, hy0, hr, col, a);
      p.fillCircle(hx1, hy1, hr, col, a);
      const float sx0 = hx0 + hr * 0.85f, sx1 = hx1 + hr * 0.85f;
      const float top0 = cy - r * 0.55f, top1 = cy - r * 0.72f;
      p.line(sx0, hy0, sx0, top0, t, col, a);
      p.line(sx1, hy1, sx1, top1, t, col, a);
      p.line(sx0, top0, sx1, top1, t * 1.6f, col, a);
      break;
    }
    case Section::Tasks: {
      // Check box + two lines.
      p.strokeRoundRect(cx - r * 0.85f, cy - r * 0.62f, r * 0.62f, r * 0.62f, r * 0.14f, t, col, a);
      drawCheck(p, cx - r * 0.54f, cy - r * 0.33f, r * 0.62f, t, col, a);
      p.line(cx - 0.05f * r, cy - r * 0.40f, cx + r * 0.85f, cy - r * 0.40f, t, col, a);
      p.line(cx - r * 0.85f, cy + r * 0.40f, cx + r * 0.85f, cy + r * 0.40f, t, col, a);
      p.line(cx - r * 0.85f, cy + r * 0.80f, cx + r * 0.40f, cy + r * 0.80f, t, col, a);
      break;
    }
    case Section::Bluetooth: {
      // The Bluetooth rune.
      const float x = cx - r * 0.06f, top = cy - r * 0.85f, bot = cy + r * 0.85f;
      const float w = r * 0.42f;
      p.line(x, top, x, bot, t, col, a);
      p.line(x, top, x + w, top + r * 0.42f, t, col, a);
      p.line(x + w, top + r * 0.42f, x - w, cy + r * 0.42f, t, col, a);
      p.line(x, bot, x + w, bot - r * 0.42f, t, col, a);
      p.line(x + w, bot - r * 0.42f, x - w, cy - r * 0.42f, t, col, a);
      break;
    }
    case Section::Device: {
      // Chip with pins.
      const float h = r * 0.62f;
      p.strokeRoundRect(cx - h, cy - h, 2 * h, 2 * h, r * 0.16f, t, col, a);
      p.fillRoundRect(cx - h * 0.42f, cy - h * 0.42f, h * 0.84f, h * 0.84f, r * 0.06f, col, a);
      for (int i = -1; i <= 1; ++i) {
        const float o = static_cast<float>(i) * h * 0.55f;
        p.line(cx + o, cy - h, cx + o, cy - r * 0.95f, t, col, a);
        p.line(cx + o, cy + h, cx + o, cy + r * 0.95f, t, col, a);
        p.line(cx - h, cy + o, cx - r * 0.95f, cy + o, t, col, a);
        p.line(cx + h, cy + o, cx + r * 0.95f, cy + o, t, col, a);
      }
      break;
    }
  }
}

namespace {
constexpr float kBackW = 128.0f;
constexpr float kBackH = 30.0f;
constexpr float kBackY = 30.0f;
}  // namespace

void drawSectionHeader(Canvas& c, Painter& p, Section s, bool backPressed, const char* subtitle) {
  const float x = kCx - kBackW / 2.0f;
  p.fillRoundRect(x, kBackY, kBackW, kBackH, kBackH / 2.0f, backPressed ? colCardPressed() : colCard());
  const Font& f = fontSmall();
  const char* label = "Übersicht";
  const int lw = f.measure(label);
  const int total = lw + 14;
  const float lx = kCx - total / 2.0f;
  const float my = kBackY + kBackH / 2.0f;
  p.line(lx + 6.0f, my - 5.5f, lx + 1.0f, my, 2.0f, colEye());
  p.line(lx + 1.0f, my, lx + 6.0f, my + 5.5f, 2.0f, colEye());
  f.draw(c, static_cast<int>(lx) + 14, static_cast<int>(kBackY) + 21, label, colText(), 255, c.bounds());
  centerText(c, fontHeading(), kSectionTitleBaseline - 10, sectionTitle(s), colEye(), 255, 2);
  if (subtitle) {
    centerText(c, fontSmall(), kSectionTitleBaseline + 12, subtitle, colDim());
    return;
  }
  // Section dots.
  const float dy = static_cast<float>(kSectionTitleBaseline) + 4.0f;
  for (int i = 0; i < kSectionCount; ++i) {
    const float dx = kCx + (static_cast<float>(i) - 1.5f) * 12.0f;
    const bool on = i == static_cast<int>(s);
    p.fillCircle(dx, dy, on ? 3.2f : 2.4f, on ? colEye() : colDim(), on ? 255 : 120);
  }
}

bool hitBack(int x, int y) {
  return x >= kCx - kBackW / 2.0f - 20.0f && x <= kCx + kBackW / 2.0f + 20.0f && y >= 10 &&
         y <= kBackY + kBackH + 12.0f;
}

void drawStatusPill(Canvas& c, Painter& p, int baseline, const char* text, Color dot, uint8_t dotAlpha) {
  const Font& f = fontSmall();
  const int tw = f.measure(text);
  const float pillW = static_cast<float>(tw) + 40.0f;
  const float pillH = 26.0f;
  const float px = kCx - pillW / 2.0f;
  const float py = static_cast<float>(baseline) - 18.0f;
  p.fillRoundRect(px, py, pillW, pillH, pillH / 2.0f, colCard());
  p.fillCircle(px + 15.0f, py + pillH / 2.0f, 4.0f, dot, dotAlpha);
  f.draw(c, static_cast<int>(px) + 26, baseline, text, colDim(), 255, c.bounds());
}

}  // namespace ui
}  // namespace re
