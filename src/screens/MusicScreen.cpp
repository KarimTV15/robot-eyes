#include "MusicScreen.h"

#include <cmath>
#include <cstdio>

#include "config.h"

namespace re {

namespace {

constexpr float kCoverY = 146.0f;
constexpr float kCoverR = 38.0f;
constexpr float kTagY = 198.0f;  // "SIMULATION" pill centre
constexpr int kTitleBaseline = 234;
constexpr int kArtistBaseline = 256;
constexpr float kBarY = 274.0f;
constexpr float kBarX0 = 122.0f;
constexpr float kBarX1 = 238.0f;
constexpr float kControlsY = 314.0f;
constexpr float kSideDx = 64.0f;
constexpr float kPlayR = 24.0f;
constexpr float kSideR = 19.0f;
constexpr uint32_t kFlashMs = 180;

void formatTime(float sec, char* out, size_t cap) {
  if (sec < 0.0f) sec = 0.0f;
  const int s = static_cast<int>(sec);
  std::snprintf(out, cap, "%d:%02d", s / 60, s % 60);
}

void drawTriangle(Painter& p, float x, float y, float size, bool right, Color col) {
  // Filled triangle from horizontal lines (Painter has no polygon fill).
  const float h = size, w = size * 0.9f;
  const int steps = static_cast<int>(h * 2.0f);
  for (int i = 0; i <= steps; ++i) {
    const float t = static_cast<float>(i) / static_cast<float>(steps);
    const float yy = y - h / 2.0f + t * h;
    const float half = (1.0f - std::fabs(t - 0.5f) * 2.0f) * w;
    if (right) p.line(x - w / 2.0f, yy, x - w / 2.0f + half, yy, 1.2f, col);
    else p.line(x + w / 2.0f - half, yy, x + w / 2.0f, yy, 1.2f, col);
  }
}

}  // namespace

Rect MusicScreen::buttonRect(int id) {
  const float cx = ui::kCx + static_cast<float>(id - 1) * kSideDx;
  const float r = id == kPlayPause ? kPlayR : kSideR;
  const int pad = 8;
  return Rect{static_cast<int>(cx - r) - pad, static_cast<int>(kControlsY - r) - pad,
              static_cast<int>(cx + r) + pad, static_cast<int>(kControlsY + r) + pad};
}

bool MusicScreen::controlsAvailable(const MediaState& m) const {
  return m.status == MediaSourceStatus::Ready || m.status == MediaSourceStatus::Simulated;
}

int MusicScreen::hitTest(int x, int y) const {
  if (ui::hitBack(x, y)) return kBackButton;
  MediaState m;
  if (ctx().media) ctx().media->snapshot(m);
  if (!controlsAvailable(m)) return kNoButton;
  for (int id = kPrev; id <= kNext; ++id) {
    const Rect r = buttonRect(id);
    if (x >= r.x0 && x < r.x1 && y >= r.y0 && y < r.y1) return id;
  }
  return kNoButton;
}

void MusicScreen::onButton(int id, uint32_t now) {
  IMediaSource* src = ctx().media;
  if (!src) {
    lastSendOk_ = false;
    return;
  }
  MediaCommand cmd = MediaCommand::TogglePlayPause;
  if (id == kPrev) cmd = MediaCommand::PreviousTrack;
  else if (id == kNext) cmd = MediaCommand::NextTrack;
  else if (id != kPlayPause) return;
  lastSendOk_ = src->send(cmd);
  flashButton_ = id;
  flashMs_ = now;
}

uint32_t MusicScreen::viewKey(uint32_t now) const {
  uint32_t k = 7;
  if (ctx().media) {
    MediaState m;
    ctx().media->snapshot(m);
    k = k * 31u + ctx().media->version();
    // Progress label changes once per second while playing.
    if (m.isPlaying() && m.durationSec > 0.0f) k = k * 31u + static_cast<uint32_t>(m.elapsedAt(now));
    // Cover "equalizer" animates while playing (~15 steps per second).
    if (m.isPlaying()) k = k * 31u + now / 66u;
  }
  const bool flashing = flashButton_ >= 0 && now - flashMs_ < kFlashMs;
  k = k * 31u + (flashing ? static_cast<uint32_t>(flashButton_ + 1) : 0u);
  return k;
}

void MusicScreen::drawCover(Painter& p, const MediaState& m, uint32_t now) {
  // Placeholder cover: AMS has no artwork, so it is always drawn.
  p.fillCircle(ui::kCx, kCoverY, kCoverR + 6.0f, ui::colEye(), 26);
  p.fillCircle(ui::kCx, kCoverY, kCoverR, ui::colCard());
  p.strokeCircle(ui::kCx, kCoverY, kCoverR, 2.0f, ui::colEye(), m.isPlaying() ? 200 : 90);
  if (m.isPlaying()) {
    // Equalizer bars (animation only; not derived from the audio).
    for (int i = 0; i < 5; ++i) {
      const float ph = static_cast<float>(now % 1200) / 1200.0f * 6.2831853f + static_cast<float>(i) * 1.3f;
      const float h = 8.0f + 14.0f * (0.5f + 0.5f * std::sin(ph * (1.0f + 0.27f * static_cast<float>(i))));
      const float x = ui::kCx + static_cast<float>(i - 2) * 11.0f;
      p.fillRoundRect(x - 3.0f, kCoverY + 12.0f - h, 6.0f, h, 3.0f, ui::colEye());
    }
  } else {
    ui::drawSectionIcon(p, ui::Section::Music, ui::kCx, kCoverY, 19.0f,
                        m.hasTrack ? ui::colEye() : ui::colDim());
  }
}

void MusicScreen::drawControls(Painter& p, const MediaState& m) {
  const uint32_t t = now();
  const bool flashing = flashButton_ >= 0 && t - flashMs_ < kFlashMs;
  for (int id = kPrev; id <= kNext; ++id) {
    const float cx = ui::kCx + static_cast<float>(id - 1) * kSideDx;
    const bool hot = pressedButton() == id || (flashing && flashButton_ == id);
    if (id == kPlayPause) {
      p.fillCircle(cx, kControlsY, kPlayR, hot ? ui::colText() : ui::colEye());
      const Color ic = ui::colCard();
      if (m.isPlaying()) {
        p.fillRoundRect(cx - 8.0f, kControlsY - 9.0f, 5.5f, 18.0f, 1.5f, ic);
        p.fillRoundRect(cx + 2.5f, kControlsY - 9.0f, 5.5f, 18.0f, 1.5f, ic);
      } else {
        drawTriangle(p, cx + 2.0f, kControlsY, 18.0f, true, ic);
      }
      continue;
    }
    p.fillCircle(cx, kControlsY, kSideR, hot ? ui::colCardPressed() : ui::colCard());
    const bool next = id == kNext;
    const Color ic = ui::colText();
    const float dir = next ? 1.0f : -1.0f;
    drawTriangle(p, cx - dir * 2.5f, kControlsY, 12.0f, next, ic);
    p.line(cx + dir * 6.5f, kControlsY - 6.0f, cx + dir * 6.5f, kControlsY + 6.0f, 2.4f, ic);
  }
}

void MusicScreen::draw(Canvas& c, Painter& p, uint32_t now) {
  ui::drawSectionHeader(c, p, ui::Section::Music, pressedButton() == kBackButton);
  MediaState m;
  if (ctx().media) ctx().media->snapshot(m);
  drawCover(p, m, now);

  const Font& tf = fontTitle();
  const Font& sf = fontSmall();
  const bool live = controlsAvailable(m);
  if (!live || !m.hasTrack) {
    const char* line2 = "";
    switch (m.status) {
      case MediaSourceStatus::Unavailable: line2 = "iPhone nicht verbunden"; break;
      case MediaSourceStatus::Searching: line2 = "Suche Mediendienst \xE2\x80\xA6"; break;
      case MediaSourceStatus::NotOffered: line2 = "iPhone bietet keine Mediensteuerung an"; break;
      case MediaSourceStatus::Ready:
      case MediaSourceStatus::Simulated: line2 = "Gerade wird nichts abgespielt"; break;
    }
    ui::centerText(c, sf, kTitleBaseline - 8, "Keine Medieninformationen", ui::colText());
    ui::centerText(c, sf, kTitleBaseline + 12, "verfügbar", ui::colText());
    ui::centerTextFit(c, sf, kArtistBaseline + 16, line2, 280, ui::colDim());
  } else {
    ui::centerTextFit(c, tf, kTitleBaseline, m.title[0] ? m.title : "Unbekannter Titel", 268, ui::colText());
    char who[120];
    if (m.artist[0]) std::snprintf(who, sizeof(who), "%s", m.artist);
    else if (m.album[0]) std::snprintf(who, sizeof(who), "%s", m.album);
    else who[0] = '\0';
    ui::centerTextFit(c, sf, kArtistBaseline, who, 256, ui::colDim());
    // Progress only when the phone sent real timing.
    const float el = m.elapsedAt(now);
    if (m.durationSec > 0.0f && el >= 0.0f) {
      float f = el / m.durationSec;
      if (f > 1.0f) f = 1.0f;
      p.fillRoundRect(kBarX0, kBarY - 2.0f, kBarX1 - kBarX0, 4.0f, 2.0f, ui::colCard());
      if (f > 0.0f) p.fillRoundRect(kBarX0, kBarY - 2.0f, (kBarX1 - kBarX0) * f, 4.0f, 2.0f, ui::colEye());
      char a[12], b[12];
      formatTime(el, a, sizeof(a));
      formatTime(m.durationSec, b, sizeof(b));
      const int aw = sf.measure(a);
      sf.draw(c, static_cast<int>(kBarX0) - 10 - aw, static_cast<int>(kBarY) + 6, a, ui::colDim(), 255, c.bounds());
      sf.draw(c, static_cast<int>(kBarX1) + 10, static_cast<int>(kBarY) + 6, b, ui::colDim(), 255, c.bounds());
    }
  }
  if (live) drawControls(p, m);
  if (m.status == MediaSourceStatus::Simulated) {
    // Never mistaken for real phone data.
    const char* tag = "SIMULATION";
    const int w = sf.measure(tag, 1);
    p.fillRoundRect(ui::kCx - w / 2.0f - 10.0f, kTagY - 10.0f, w + 20.0f, 20.0f, 10.0f, ui::colHigh(), 230);
    sf.draw(c, static_cast<int>(ui::kCx) - w / 2, static_cast<int>(kTagY) + 6, tag, ui::colText(), 255, c.bounds(), 1);
  }
}

}  // namespace re
