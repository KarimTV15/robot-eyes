#include "InfoScreens.h"

#include <cmath>
#include <cstdio>

#include "StatusText.h"
#include "config.h"
#include "protocol_config.h"

namespace re {

namespace {

constexpr int kRowH = 27;
constexpr int kRowsLeft = 58;
constexpr int kRowsRight = 302;

void formatBytes(uint32_t bytes, char* out, size_t cap) {
  if (bytes >= 1024u * 1024u) {
    // German decimal comma.
    const uint32_t tenths = bytes / (1024u * 1024u / 10u);
    std::snprintf(out, cap, "%u,%u MB", static_cast<unsigned>(tenths / 10), static_cast<unsigned>(tenths % 10));
  } else {
    std::snprintf(out, cap, "%u KB", static_cast<unsigned>(bytes / 1024u));
  }
}

}  // namespace

int InfoScreen::hitTest(int x, int y) const { return ui::hitBack(x, y) ? kBackButton : kNoButton; }

void InfoScreen::drawRows(Canvas& c, Painter& p, const InfoRow* rows, int count, int top) {
  const Font& f = fontSmall();
  // One column for all rows, as wide as the round edge allows at the
  // tightest row (each text line spans base-15 .. base+5).
  int l = kRowsLeft, r = kRowsRight;
  for (int i = 0; i < count; ++i) {
    const int base = top + i * kRowH;
    const float yTop = static_cast<float>(base - 15) - ui::kCy, yBot = static_cast<float>(base + 5) - ui::kCy;
    const float dy = std::fabs(yTop) > std::fabs(yBot) ? std::fabs(yTop) : std::fabs(yBot);
    const float rr = cfg::kSafeRadius - 6.0f;
    const float half = dy < rr ? std::sqrt(rr * rr - dy * dy) : 0.0f;
    const int rl = static_cast<int>(ui::kCx - half + 6.0f), rrr = static_cast<int>(ui::kCx + half - 6.0f);
    if (rl > l) l = rl;
    if (rrr < r) r = rrr;
  }
  for (int i = 0; i < count; ++i) {
    const int base = top + i * kRowH;
    f.draw(c, l, base, rows[i].label, ui::colDim(), 255, c.bounds());
    char fit[48];
    const int lw = f.measure(rows[i].label);
    f.ellipsize(rows[i].value, r - l - lw - 14, fit, sizeof(fit));
    const int vw = f.measure(fit);
    f.draw(c, r - vw, base, fit, rows[i].color, 255, c.bounds());
    if (i + 1 < count) p.line(static_cast<float>(l), base + 10.0f, static_cast<float>(r), base + 10.0f, 1.0f,
                              ui::colCard());
  }
}

// ------------------------------------------------------------ Bluetooth --
uint32_t BluetoothScreen::viewKey(uint32_t now) const {
  uint32_t k = 3;
  const RobotLink* l = ctx().link;
  if (l) {
    k = k * 31u + static_cast<uint32_t>(l->indicator());
    k = k * 31u + static_cast<uint32_t>(l->linkState());
    k = k * 31u + l->attMtu();
    k = k * 31u + l->contentVersion();
    if (l->indicator() == SyncIndicator::Syncing) k = k * 31u + now / 66u;
  }
  if (ctx().media) k = k * 31u + ctx().media->version();
  return k * 31u + now / 1000u;  // "vor x Min." ages
}

void BluetoothScreen::draw(Canvas& c, Painter& p, uint32_t now) {
  ui::drawSectionHeader(c, p, ui::Section::Bluetooth, pressedButton() == kBackButton);
  const RobotLink* l = ctx().link;
  const bool on = l && l->connected();
  // Big status: rune in a ring.
  const float iy = 132.0f;
  p.fillCircle(ui::kCx, iy, 22.0f, on ? ui::colEye() : ui::colCard(), on ? 50 : 255);
  p.strokeCircle(ui::kCx, iy, 22.0f, 2.0f, on ? ui::colEye() : ui::colDim());
  ui::drawSectionIcon(p, ui::Section::Bluetooth, ui::kCx, iy, 12.0f, on ? ui::colEye() : ui::colDim());
  const SyncStatus st = syncStatus(l, now);
  ui::centerText(c, fontTitle(), 180, on ? "Verbunden" : "Nicht verbunden", on ? ui::colText() : ui::colDim());
  char ago[24], last[64];
  if (l && l->lastSyncMs()) formatAgo(now - l->lastSyncMs(), ago, sizeof(ago));
  else std::snprintf(ago, sizeof(ago), "%s", l && l->everSynced() ? "vor dem Neustart" : "noch nie");
  std::snprintf(last, sizeof(last), "Zuletzt synchronisiert: %s", ago);
  ui::centerTextFit(c, fontSmall(), 204, last, 300, ui::colDim());

  InfoRow rows[3];
  int n = 0;
  rows[n].label = "Musik";
  MediaState m;
  if (ctx().media) ctx().media->snapshot(m);
  const char* ms = "nicht verfügbar";
  switch (m.status) {
    case MediaSourceStatus::Ready: ms = "Steuerung bereit"; break;
    case MediaSourceStatus::Searching: ms = "suche \xE2\x80\xA6"; break;
    case MediaSourceStatus::NotOffered: ms = "nicht angeboten"; break;
    case MediaSourceStatus::Simulated: ms = "Simulation"; break;
    default: break;
  }
  std::snprintf(rows[n].value, sizeof(rows[n].value), "%s", ms);
  rows[n++].color = m.status == MediaSourceStatus::Ready ? ui::colOk() : ui::colText();
  rows[n].label = "Status";
  std::snprintf(rows[n].value, sizeof(rows[n].value), "%s", st.text);
  rows[n++].color = st.active ? st.dot : ui::colText();
  rows[n].label = "Name";
  std::snprintf(rows[n].value, sizeof(rows[n].value), "%s", proto::kDeviceName);
  rows[n++].color = ui::colText();
  drawRows(c, p, rows, n, 240);
  if (!on) ui::centerTextFit(c, fontSmall(), 336, "In Bluefy verbinden", 170, ui::colEye());
}

// --------------------------------------------------------------- Device --
uint32_t DeviceScreen::viewKey(uint32_t now) const {
  uint32_t k = 5;
  if (ctx().link) k = k * 31u + static_cast<uint32_t>(ctx().link->indicator());
  return k * 31u + now / 1000u;
}

void DeviceScreen::draw(Canvas& c, Painter& p, uint32_t now) {
  ui::drawSectionHeader(c, p, ui::Section::Device, pressedButton() == kBackButton);
  InfoRow rows[7];
  int n = 0;
  rows[n].label = "Firmware";
  std::snprintf(rows[n].value, sizeof(rows[n].value), "%s", proto::kFirmwareVersion);
  rows[n++].color = ui::colText();
  const SyncStatus st = syncStatus(ctx().link, now);
  rows[n].label = "Bluetooth";
  std::snprintf(rows[n].value, sizeof(rows[n].value), "%s", st.text);
  rows[n++].color = st.active ? st.dot : ui::colText();
  MemoryInfo mem;
  if (ctx().system) mem = ctx().system->memory();
  rows[n].label = "Arbeitsspeicher";
  if (mem.available) {
    char b[24];
    formatBytes(mem.heapFree, b, sizeof(b));
    std::snprintf(rows[n].value, sizeof(rows[n].value), "%s frei", b);
  } else {
    std::snprintf(rows[n].value, sizeof(rows[n].value), "\xE2\x80\x93");  // not measured here
  }
  rows[n++].color = ui::colText();
  rows[n].label = "PSRAM";
  if (mem.available && mem.psramTotal > 0) {
    char b[24];
    formatBytes(mem.psramFree, b, sizeof(b));
    std::snprintf(rows[n].value, sizeof(rows[n].value), "%s frei", b);
  } else {
    std::snprintf(rows[n].value, sizeof(rows[n].value), "\xE2\x80\x93");  // not measured here
  }
  rows[n++].color = ui::colText();
  rows[n].label = "Display";
  if (ctx().perf && ctx().perf->averageFps() > 0.5f)
    std::snprintf(rows[n].value, sizeof(rows[n].value), "%d\xC3\x97%d \xC2\xB7 %d FPS", cfg::kDisplayWidth,
                  cfg::kDisplayHeight, static_cast<int>(ctx().perf->averageFps() + 0.5f));
  else
    std::snprintf(rows[n].value, sizeof(rows[n].value), "%d\xC3\x97%d", cfg::kDisplayWidth, cfg::kDisplayHeight);
  rows[n++].color = ui::colText();
  rows[n].label = "Aufgaben";
  if (ctx().link)
    std::snprintf(rows[n].value, sizeof(rows[n].value), "%d gespeichert", static_cast<int>(ctx().link->state().count));
  else
    std::snprintf(rows[n].value, sizeof(rows[n].value), "nicht verfügbar");
  rows[n++].color = ui::colText();
  // The board has no battery measurement (HARDWARE_REFERENCE.md).
  rows[n].label = "Akku";
  std::snprintf(rows[n].value, sizeof(rows[n].value), "keine Messung");
  rows[n++].color = ui::colDim();
  drawRows(c, p, rows, n, 122);  // 7 rows: the last must stay off the round edge
}

}  // namespace re
