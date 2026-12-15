#include "DashboardScreen.h"

#include <cstdio>

#include "StatusText.h"
#include "config.h"
#include "protocol_config.h"

namespace re {

namespace {

constexpr int kTileW = 116;
constexpr int kTileH = 94;
constexpr int kGap = 10;
constexpr int kGridTop = 88;
constexpr int kEyesW = 112;
constexpr int kEyesH = 34;
constexpr int kEyesTop = 296;

}  // namespace

ScreenId sectionScreen(ui::Section s) {
  switch (s) {
    case ui::Section::Music: return ScreenId::Music;
    case ui::Section::Tasks: return ScreenId::Todo;
    case ui::Section::Bluetooth: return ScreenId::Bluetooth;
    case ui::Section::Device: return ScreenId::Device;
  }
  return ScreenId::None;
}

Rect DashboardScreen::tileRect(ui::Section s) {
  const int i = static_cast<int>(s);
  const int col = i % 2, row = i / 2;
  const int x0 = static_cast<int>(ui::kCx) - kGap / 2 - kTileW + col * (kTileW + kGap);
  const int y0 = kGridTop + row * (kTileH + kGap);
  return Rect{x0, y0, x0 + kTileW, y0 + kTileH};
}

Rect DashboardScreen::eyesButtonRect() {
  const int x0 = static_cast<int>(ui::kCx) - kEyesW / 2;
  return Rect{x0, kEyesTop, x0 + kEyesW, kEyesTop + kEyesH};
}

int DashboardScreen::hitTest(int x, int y) const {
  for (int i = 0; i < ui::kSectionCount; ++i) {
    const Rect r = tileRect(static_cast<ui::Section>(i));
    if (x >= r.x0 - kGap / 2 && x < r.x1 + kGap / 2 && y >= r.y0 - kGap / 2 && y < r.y1 + kGap / 2) return i;
  }
  const Rect e = eyesButtonRect();
  if (x >= e.x0 - 16 && x < e.x1 + 16 && y >= e.y0 - 6 && y < e.y1 + 14) return kEyesButton;
  return kNoButton;
}

void DashboardScreen::onButton(int id, uint32_t now) {
  static_cast<void>(now);
  if (id == kEyesButton) navigate(ScreenId::Eyes, 0);
  else if (id >= 0 && id < ui::kSectionCount) navigate(sectionScreen(static_cast<ui::Section>(id)), 0);
}

void DashboardScreen::tileStatus(ui::Section s, uint32_t now, char* out, size_t cap, Color& color) const {
  const MenuContext& c = ctx();
  color = ui::colDim();
  switch (s) {
    case ui::Section::Music: {
      MediaState m;
      if (c.media) c.media->snapshot(m);
      if (m.status == MediaSourceStatus::Ready || m.status == MediaSourceStatus::Simulated) {
        if (m.isPlaying()) {
          std::snprintf(out, cap, "Spielt");
          color = ui::colEye();
        } else if (m.hasTrack) {
          std::snprintf(out, cap, "Pausiert");
        } else {
          std::snprintf(out, cap, "Gestoppt");
        }
      } else if (m.status == MediaSourceStatus::Searching) {
        std::snprintf(out, cap, "Suche \xE2\x80\xA6");
      } else if (m.status == MediaSourceStatus::NotOffered) {
        std::snprintf(out, cap, "Kein Dienst");
      } else {
        std::snprintf(out, cap, "Kein iPhone");
      }
      break;
    }
    case ui::Section::Tasks: {
      // Tile subtitles must fit ~104 px: keep them short.
      if (!c.link) {
        std::snprintf(out, cap, "Aus");
        break;
      }
      const int n = c.link->state().activeCount();
      if (c.link->state().count == 0) {
        std::snprintf(out, cap, "Keine");
      } else {
        std::snprintf(out, cap, "%d offen", n);
        color = n > 0 ? ui::colEye() : ui::colOk();
      }
      break;
    }
    case ui::Section::Bluetooth: {
      // Short forms of the six connection states (the tile is ~104 px wide).
      const PresencePhase pp = c.link ? c.link->presence().phase() : PresencePhase::NotConnected;
      switch (pp) {
        case PresencePhase::Connected:
        case PresencePhase::Syncing:
          std::snprintf(out, cap, "Verbunden");
          color = ui::colOk();
          break;
        case PresencePhase::Connecting: std::snprintf(out, cap, "Verbinde \xE2\x80\xA6"); color = ui::colEye(); break;
        case PresencePhase::Lost: std::snprintf(out, cap, "Verloren"); color = ui::colHigh(); break;
        case PresencePhase::Reconnecting: std::snprintf(out, cap, "Wartet \xE2\x80\xA6"); break;
        case PresencePhase::NotConnected: std::snprintf(out, cap, "Getrennt"); break;
      }
      break;
    }
    case ui::Section::Device:
      std::snprintf(out, cap, "v%s", proto::kFirmwareVersion);
      break;
  }
  static_cast<void>(now);
}

uint32_t DashboardScreen::viewKey(uint32_t now) const {
  const MenuContext& c = ctx();
  uint32_t k = 17;
  if (c.link) {
    k = k * 31u + c.link->contentVersion();
    k = k * 31u + static_cast<uint32_t>(c.link->indicator());
    k = k * 31u + (c.link->connected() ? 1u : 0u);
  }
  if (c.media) k = k * 31u + c.media->version();
  static_cast<void>(now);
  return k;
}

void DashboardScreen::draw(Canvas& c, Painter& p, uint32_t now) {
  ui::centerText(c, fontHeading(), 66, "Übersicht", ui::colEye(), 255, 2);
  const int pressed = pressedButton();
  for (int i = 0; i < ui::kSectionCount; ++i) {
    const ui::Section s = static_cast<ui::Section>(i);
    const Rect r = tileRect(s);
    const float x = static_cast<float>(r.x0), y = static_cast<float>(r.y0);
    const float w = static_cast<float>(r.x1 - r.x0), h = static_cast<float>(r.y1 - r.y0);
    p.fillRoundRect(x, y, w, h, 20.0f, pressed == i ? ui::colCardPressed() : ui::colCard());
    const float cx = x + w / 2.0f;
    ui::drawSectionIcon(p, s, cx, y + 28.0f, 13.0f, ui::colEye());
    const Font& tf = fontSmall();
    const char* label = ui::sectionTitle(s);
    const int lw = tf.measure(label);
    tf.draw(c, static_cast<int>(cx) - lw / 2, r.y0 + 64, label, ui::colText(), 255, c.bounds());
    char status[32];
    Color sc;
    tileStatus(s, now, status, sizeof(status), sc);
    char fit[40];
    tf.ellipsize(status, kTileW - 12, fit, sizeof(fit));
    const int sw = tf.measure(fit);
    tf.draw(c, static_cast<int>(cx) - sw / 2, r.y0 + 84, fit, sc, 255, c.bounds());
  }
  // "Augen" button: back to the face.
  const Rect e = eyesButtonRect();
  const float ex = static_cast<float>(e.x0), ey = static_cast<float>(e.y0);
  p.fillRoundRect(ex, ey, static_cast<float>(kEyesW), static_cast<float>(kEyesH), kEyesH / 2.0f,
                  pressed == kEyesButton ? ui::colCardPressed() : ui::colCard());
  // Two tiny eyes as the icon.
  const float iy = ey + kEyesH / 2.0f;
  const Font& f = fontSmall();
  const char* label = "Augen";
  const int lw = f.measure(label);
  const float total = 22.0f + static_cast<float>(lw);
  const float ix = ui::kCx - total / 2.0f;
  p.fillRoundRect(ix, iy - 6.0f, 7.0f, 12.0f, 3.0f, ui::colEye());
  p.fillRoundRect(ix + 10.0f, iy - 6.0f, 7.0f, 12.0f, 3.0f, ui::colEye());
  f.draw(c, static_cast<int>(ix + 22.0f), e.y0 + 23, label, ui::colText(), 255, c.bounds());
}

}  // namespace re
