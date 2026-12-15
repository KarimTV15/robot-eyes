#include "MusicScreen.h"

#include <cmath>
#include <cstdio>

#include "../media/Artwork.h"
#include "../sync/RobotLink.h"
#include "config.h"

namespace re {

namespace {

// Layout without the "Übersicht" pill and section dots (swipe left/right
// goes back to the overview), leaving room for larger controls.
constexpr int kHeadingBaseline = 56;
// Album cover (96 x 96 from the phone) and its placeholder card.
constexpr int kArtX = 180 - proto::kArtSize / 2;
constexpr int kArtY = 68;
constexpr float kArtRadius = 12.0f;
constexpr float kCoverY = static_cast<float>(kArtY) + proto::kArtSize / 2.0f;  // round placeholder
constexpr float kCoverR = 40.0f;
constexpr float kTagY = 168.0f;  // "SIMULATION" pill centre
constexpr int kTitleBaseline = 200;
constexpr int kArtistBaseline = 222;
constexpr float kBarY = 240.0f;
constexpr float kBarX0 = 118.0f;
constexpr float kBarX1 = 242.0f;
constexpr float kControlsY = 288.0f;
constexpr float kSideDx = 80.0f;
constexpr float kPlayR = 32.0f;
constexpr float kSideR = 25.0f;
constexpr uint32_t kFlashMs = 180;

void formatTime(float sec, char* out, size_t cap) {
  if (sec < 0.0f) sec = 0.0f;
  const int s = static_cast<int>(sec);
  std::snprintf(out, cap, "%d:%02d", s / 60, s % 60);
}

void drawTriangle(Painter& p, float x, float y, float size, bool right, Color col) {
  const float h = size, w = size * 0.9f;
  if (right) p.fillTriangle(x - w / 2.0f, y - h / 2.0f, x - w / 2.0f, y + h / 2.0f, x + w / 2.0f, y, col);
  else p.fillTriangle(x + w / 2.0f, y - h / 2.0f, x + w / 2.0f, y + h / 2.0f, x - w / 2.0f, y, col);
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

const ArtworkStore* MusicScreen::art() const { return ctx().link ? ctx().link->artwork() : nullptr; }

uint32_t MusicScreen::viewKey(uint32_t now) const {
  uint32_t k = 7;
  if (const ArtworkStore* a = art()) {
    const ArtView v = a->view(now);
    k = k * 31u + a->version() * 7u + static_cast<uint32_t>(v);
    if (v == ArtView::Loading) k = k * 31u + now / 60u;  // running dots
  }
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

void MusicScreen::drawCover(Canvas& c, Painter& p, const MediaState& m, uint32_t now) {
  const ArtworkStore* a = art();
  const ArtView v = a && m.hasTrack ? a->view(now) : ArtView::NoTrack;
  if (v == ArtView::Ready) {
    // The real cover, sent by the phone app (simulation: a test pattern).
    const float x = static_cast<float>(kArtX), y = static_cast<float>(kArtY), s = static_cast<float>(proto::kArtSize);
    p.fillRoundRect(x - 5.0f, y - 5.0f, s + 10.0f, s + 10.0f, kArtRadius + 5.0f, ui::colEye(), 22);
    p.image565(kArtX, kArtY, proto::kArtSize, proto::kArtSize, a->currentPixels(), kArtRadius);
    return;
  }
  if (v == ArtView::Loading || v == ArtView::Unavailable) {
    // Placeholder card (cover height, wider for the text), saying why there is none.
    constexpr float kCardW = 140.0f;
    const float x = ui::kCx - kCardW / 2.0f, y = static_cast<float>(kArtY), s = static_cast<float>(proto::kArtSize);
    p.fillRoundRect(x, y, kCardW, s, kArtRadius, ui::colCard());
    p.strokeRoundRect(x, y, kCardW, s, kArtRadius, 1.5f, ui::colEye(), v == ArtView::Loading ? 160 : 70);
    const float iy = y + 26.0f;
    if (v == ArtView::Loading) {
      // Three dots running while the phone looks for the cover.
      for (int i = 0; i < 3; ++i) {
        const float ph = static_cast<float>((now + static_cast<uint32_t>(i) * 180u) % 900u) / 900.0f;
        const uint8_t al = static_cast<uint8_t>(70.0f + 185.0f * (0.5f + 0.5f * std::cos(ph * 6.2831853f)));
        p.fillCircle(ui::kCx + static_cast<float>(i - 1) * 14.0f, iy, 4.0f, ui::colEye(), al);
      }
    } else {
      ui::drawSectionIcon(p, ui::Section::Music, ui::kCx, iy, 13.0f, ui::colDim());
    }
    const Font& sf = fontSmall();
    const char* l1 = v == ArtView::Loading ? "Cover" : "Kein Cover";
    const char* l2 = v == ArtView::Loading ? "wird geladen" : "verfügbar";
    ui::centerText(c, sf, kArtY + 60, l1, ui::colDim());
    ui::centerText(c, sf, kArtY + 78, l2, ui::colDim());
    return;
  }
  // Nothing playing / no media service: the round music placeholder.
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
        p.fillRoundRect(cx - 10.5f, kControlsY - 12.0f, 7.5f, 24.0f, 2.0f, ic);
        p.fillRoundRect(cx + 3.0f, kControlsY - 12.0f, 7.5f, 24.0f, 2.0f, ic);
      } else {
        drawTriangle(p, cx + 3.0f, kControlsY, 24.0f, true, ic);
      }
      continue;
    }
    p.fillCircle(cx, kControlsY, kSideR, hot ? ui::colCardPressed() : ui::colCard());
    const bool next = id == kNext;
    const Color ic = ui::colText();
    const float dir = next ? 1.0f : -1.0f;
    drawTriangle(p, cx - dir * 3.0f, kControlsY, 16.0f, next, ic);
    p.line(cx + dir * 8.5f, kControlsY - 8.0f, cx + dir * 8.5f, kControlsY + 8.0f, 3.0f, ic);
  }
}

void MusicScreen::draw(Canvas& c, Painter& p, uint32_t now) {
  // Only the heading: no back pill, no section dots (swipe goes back).
  ui::centerText(c, fontHeading(), kHeadingBaseline, ui::sectionTitle(ui::Section::Music), ui::colEye(), 255, 2);
  MediaState m;
  if (ctx().media) ctx().media->snapshot(m);
  drawCover(c, p, m, now);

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
