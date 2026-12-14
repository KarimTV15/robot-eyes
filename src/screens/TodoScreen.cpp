#include "TodoScreen.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "../common/Easing.h"
#include "../ui/Font.h"
#include "config.h"

namespace re {

namespace {

Color rgb8(uint8_t r, uint8_t g, uint8_t b) { return colorFrom8(r, g, b); }
Color colEye() { return rgb8(cfg::kEyeColorR, cfg::kEyeColorG, cfg::kEyeColorB); }
Color colText() { return rgb8(cfg::kTodoTextR, cfg::kTodoTextG, cfg::kTodoTextB); }
Color colDim() { return rgb8(cfg::kTodoDimR, cfg::kTodoDimG, cfg::kTodoDimB); }
Color colCard() { return rgb8(cfg::kTodoCardR, cfg::kTodoCardG, cfg::kTodoCardB); }
Color colCardPressed() { return rgb8(cfg::kTodoCardPressedR, cfg::kTodoCardPressedG, cfg::kTodoCardPressedB); }
Color colHigh() { return rgb8(cfg::kPrioHighR, cfg::kPrioHighG, cfg::kPrioHighB); }
Color colLow() { return rgb8(cfg::kPrioLowR, cfg::kPrioLowG, cfg::kPrioLowB); }
Color colOk() { return rgb8(cfg::kSyncOkR, cfg::kSyncOkG, cfg::kSyncOkB); }

constexpr float kCx = cfg::kDisplayCenterX;
constexpr float kCy = cfg::kDisplayCenterY;
constexpr int64_t kDayMs = 24LL * 3600 * 1000;

int64_t floorDiv(int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

// Civil date from days since 1970-01-01 (H. Hinnant's algorithm).
void civilFromDays(int64_t z, int& y, int& m, int& d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const int64_t doe = z - era * 146097;
  const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int64_t mp = (5 * doy + 2) / 153;
  d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
  m = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
  y = static_cast<int>(yoe + era * 400 + (m <= 2 ? 1 : 0));
}

void centerText(Canvas& c, const Font& f, int baseline, const char* text, Color color, uint8_t alpha,
                int tracking = 0) {
  const int w = f.measure(text, tracking);
  f.draw(c, static_cast<int>(kCx) - w / 2, baseline, text, color, alpha, c.bounds(), tracking);
}

void drawCheck(Painter& p, float cx, float cy, float s, float thickness, Color color, uint8_t alpha) {
  p.line(cx - 0.42f * s, cy + 0.02f * s, cx - 0.12f * s, cy + 0.32f * s, thickness, color, alpha);
  p.line(cx - 0.12f * s, cy + 0.32f * s, cx + 0.45f * s, cy - 0.30f * s, thickness, color, alpha);
}

}  // namespace

// ------------------------------------------------------------- lifecycle --
void TodoScreen::onEnter(uint32_t now) {
  lastUpdateMs_ = now;
  lastTouchMs_ = now;
  lastNowMs_ = now;
  down_ = dragging_ = horizontal_ = false;
  pressRow_ = -1;
  velocity_ = 0.0f;
  hasTarget_ = false;
  hasDrawn_ = false;
  rebuild();
  if (scroll_ > maxScroll()) scroll_ = maxScroll();
}

float TodoScreen::backlightLevel() const { return cfg::kBacklightAwake; }

void TodoScreen::rebuild() {
  rowCount_ = 0;
  taskRows_ = 0;
  contentHeight_ = 0;
  resortAtMs_ = 0;
  if (!link_) return;
  const TodoState& s = link_->state();
  builtVersion_ = link_->contentVersion();
  uint8_t order[proto::kMaxTasks];
  const int n = sortForDisplay(s, order, proto::kMaxTasks);
  int y = cfg::kTodoListPadding;
  bool section = false;
  for (int i = 0; i < n; ++i) {
    const TodoTask& t = s.tasks[order[i]];
    if (t.completed && !section) {
      section = true;
      rows_[rowCount_++] = Row{RowKind::Section, 0, y, cfg::kTodoSectionHeight};
      y += cfg::kTodoSectionHeight;
    }
    rows_[rowCount_++] = Row{RowKind::Task, order[i], y, cfg::kTodoRowHeight};
    y += cfg::kTodoRowHeight;
    ++taskRows_;
  }
  contentHeight_ = y + cfg::kTodoListPadding;
}

float TodoScreen::maxScroll() const {
  const int view = cfg::kTodoListBottom - cfg::kTodoListTop;
  return contentHeight_ > view ? static_cast<float>(contentHeight_ - view) : 0.0f;
}

int TodoScreen::displayedTask(int n) const {
  int k = 0;
  for (int i = 0; i < rowCount_; ++i) {
    if (rows_[i].kind != RowKind::Task) continue;
    if (k++ == n) return rows_[i].task;
  }
  return -1;
}

bool TodoScreen::settled() const {
  return !down_ && !hasTarget_ && std::fabs(velocity_) < 1.0f && scroll_ >= 0.0f && scroll_ <= maxScroll();
}

// ------------------------------------------------------------------ input --
int TodoScreen::hitRow(int x, int y) const {
  if (y < cfg::kTodoListTop || y >= cfg::kTodoListBottom) return -1;
  if (x < cfg::kTodoCardLeft - 8 || x > cfg::kTodoCardRight + 8) return -1;
  const float cy = static_cast<float>(y - cfg::kTodoListTop) + scroll_;
  for (int i = 0; i < rowCount_; ++i) {
    const Row& r = rows_[i];
    if (r.kind == RowKind::Task && cy >= r.y && cy < r.y + r.h) return i;
  }
  return -1;
}

void TodoScreen::toggleRow(int row, uint32_t now) {
  if (!link_ || row < 0 || row >= rowCount_ || rows_[row].kind != RowKind::Task) return;
  const TodoTask& t = link_->state().tasks[rows_[row].task];
  char id[proto::kIdLength + 1];
  std::memcpy(id, t.id, sizeof(id));
  if (!link_->toggleCompleted(id, now)) return;
  std::memcpy(animId_, id, sizeof(animId_));
  animStartMs_ = now;
  ownVersion_ = link_->contentVersion();
  builtVersion_ = ownVersion_;  // same rows, new values: keep the order for now
  resortAtMs_ = now + cfg::kTodoResortDelayMs;
}

bool TodoScreen::toggleDisplayed(int n, uint32_t now) {
  int k = 0;
  for (int i = 0; i < rowCount_; ++i) {
    if (rows_[i].kind != RowKind::Task) continue;
    if (k++ == n) {
      toggleRow(i, now);
      return true;
    }
  }
  return false;
}

void TodoScreen::scrollRows(int rows) {
  const float base = hasTarget_ ? target_ : scroll_;
  float t = base + static_cast<float>(rows * cfg::kTodoRowHeight);
  if (t < 0.0f) t = 0.0f;
  if (t > maxScroll()) t = maxScroll();
  target_ = t;
  hasTarget_ = true;
  velocity_ = 0.0f;
}

void TodoScreen::handleTouch(const TouchSample& s, uint32_t now) {
  if (!s.pressed) {
    if (suppress_) {
      suppress_ = false;
      down_ = false;
      return;
    }
    if (!down_) return;
    down_ = false;
    lastTouchMs_ = now;
    const int dx = lastX_ - startX_, dy = lastY_ - startY_;
    const uint32_t dur = now - downMs_;
    if (horizontal_) {
      if (dx <= -static_cast<int>(cfg::kSwipeMinDistPx) && dur <= cfg::kSwipeMaxMs * 2) nav_ = ScreenId::Eyes;
    } else if (dragging_) {
      // Keep the fling velocity unless the finger rested before release.
      if (now - lastMoveMs_ > 80) velocity_ = 0.0f;
      if (velocity_ > cfg::kTodoMaxFlingPxPerS) velocity_ = cfg::kTodoMaxFlingPxPerS;
      if (velocity_ < -cfg::kTodoMaxFlingPxPerS) velocity_ = -cfg::kTodoMaxFlingPxPerS;
    } else if (dx * dx + dy * dy <= static_cast<int>(cfg::kTapMoveTolerancePx * cfg::kTapMoveTolerancePx)) {
      const int row = hitRow(startX_, startY_);
      if (row >= 0) toggleRow(row, now);
    }
    dragging_ = horizontal_ = false;
    pressRow_ = -1;
    return;
  }
  if (suppress_) return;
  lastTouchMs_ = now;
  if (!down_) {
    down_ = true;
    dragging_ = horizontal_ = false;
    startX_ = lastX_ = s.x;
    startY_ = lastY_ = s.y;
    downMs_ = lastMoveMs_ = now;
    dragStartScroll_ = scroll_;
    velocity_ = 0.0f;  // catch a running fling
    hasTarget_ = false;
    pressRow_ = hitRow(s.x, s.y);
    return;
  }
  const int dx = s.x - startX_, dy = s.y - startY_;
  const float tol = cfg::kTapMoveTolerancePx;
  if (!dragging_ && !horizontal_ && static_cast<float>(dx * dx + dy * dy) > tol * tol) {
    if (std::abs(dx) > std::abs(dy)) horizontal_ = true;
    else {
      dragging_ = true;
      dragStartScroll_ = scroll_ + static_cast<float>(dy);  // no jump at the threshold
    }
    pressRow_ = -1;
  }
  if (dragging_) {
    float target = dragStartScroll_ - static_cast<float>(dy);
    const float maxS = maxScroll();
    if (target < 0.0f) target *= cfg::kTodoOverscrollFactor;
    else if (target > maxS) target = maxS + (target - maxS) * cfg::kTodoOverscrollFactor;
    const uint32_t dt = now - lastMoveMs_;
    if (dt > 0 && s.y != lastY_) {
      const float v = -static_cast<float>(s.y - lastY_) * 1000.0f / static_cast<float>(dt);
      velocity_ = velocity_ * 0.4f + v * 0.6f;
      lastMoveMs_ = now;
    }
    scroll_ = target;
  }
  lastX_ = s.x;
  lastY_ = s.y;
}

// ----------------------------------------------------------------- update --
void TodoScreen::update(uint32_t now) {
  float dt = static_cast<float>(now - lastUpdateMs_) / 1000.0f;
  if (dt > 0.1f) dt = 0.1f;
  lastUpdateMs_ = now;
  lastNowMs_ = now;
  if (!link_) return;

  // New data from the phone: rebuild now. Our own toggle: rebuild later so
  // the tapped row does not jump away under the finger.
  if (link_->contentVersion() != builtVersion_) {
    const float keep = scroll_;
    rebuild();
    scroll_ = keep;
  } else if (resortAtMs_ && static_cast<int32_t>(now - resortAtMs_) >= 0 && !down_) {
    const float keep = scroll_;
    rebuild();
    scroll_ = keep;
  }

  if (!down_) {
    const float maxS = maxScroll();
    if (hasTarget_) {
      scroll_ += (target_ - scroll_) * (1.0f - std::exp(-cfg::kTodoSpringPerS * dt));
      if (std::fabs(target_ - scroll_) < 0.5f) {
        scroll_ = target_;
        hasTarget_ = false;
      }
    } else {
      if (std::fabs(velocity_) > 0.0f) {
        scroll_ += velocity_ * dt;
        velocity_ *= std::exp(-cfg::kTodoFlingFriction * dt);
        if (scroll_ < 0.0f || scroll_ > maxS) velocity_ *= std::exp(-18.0f * dt);
        if (std::fabs(velocity_) < 15.0f) velocity_ = 0.0f;
      }
      const float bound = scroll_ < 0.0f ? 0.0f : (scroll_ > maxS ? maxS : scroll_);
      if (bound != scroll_) {
        scroll_ += (bound - scroll_) * (1.0f - std::exp(-cfg::kTodoSpringPerS * dt));
        if (std::fabs(bound - scroll_) < 0.5f) scroll_ = bound;
      }
    }
  }

  if (!down_ && now - lastTouchMs_ > cfg::kTodoIdleReturnMs) {
    nav_ = ScreenId::Eyes;
    lastTouchMs_ = now;
  }
}

// ----------------------------------------------------------------- render --
uint32_t TodoScreen::viewKey(uint32_t now) const {
  uint32_t h = 2166136261u;
  auto mix = [&h](uint32_t v) {
    h ^= v;
    h *= 16777619u;
  };
  mix(link_ ? link_->contentVersion() : 0);
  mix(builtVersion_);
  mix(static_cast<uint32_t>(rowCount_));
  mix(static_cast<uint32_t>(static_cast<int>(std::floor(scroll_ * 2.0f))));
  mix(static_cast<uint32_t>(pressRow_ + 1));
  const bool pressedVisible = down_ && !dragging_ && !horizontal_ && now - downMs_ >= cfg::kTodoPressHighlightMs;
  mix(pressedVisible ? 1u : 0u);
  if (link_) {
    mix(static_cast<uint32_t>(link_->indicator()));
    mix(link_->state().pendingCount);
    mix(link_->hasTime() ? 1u : 0u);
    if (link_->hasTime()) {
      const int64_t local = link_->unixNowMs(now) + static_cast<int64_t>(link_->tzOffsetMinutes()) * 60000;
      mix(static_cast<uint32_t>(floorDiv(local, kDayMs)));
    }
    if (link_->indicator() == SyncIndicator::Syncing) mix(now / 33);  // pulsing dot
  }
  if (animStartMs_ && now - animStartMs_ <= cfg::kTodoCheckAnimMs + 40) mix(now);
  return h;
}

Rect TodoScreen::render(Canvas& c, bool forceFull) {
  const uint32_t now = lastNowMs_;
  const uint32_t key = viewKey(now);
  if (!forceFull && hasDrawn_ && key == lastKey_) return Rect{};
  lastKey_ = key;
  hasDrawn_ = true;

  c.fill(packRGB565(cfg::kBackgroundR, cfg::kBackgroundG, cfg::kBackgroundB));
  Painter p(c);
  p.setCircleClip(kCx, kCy, cfg::kSafeRadius + 7.0f);
  drawHeader(c, p);
  if (!link_ || rowCount_ == 0) {
    drawEmpty(c, p);
  } else {
    p.setClip(Rect{0, cfg::kTodoListTop, cfg::kDisplayWidth, cfg::kTodoListBottom});
    // Fade an edge only while more content lies beyond it.
    const float view = static_cast<float>(cfg::kTodoListBottom - cfg::kTodoListTop);
    const float above = scroll_, below = static_cast<float>(contentHeight_) - scroll_ - view;
    const int fadeTop = above <= 0.0f ? 0 : (above >= cfg::kTodoFadePx ? cfg::kTodoFadePx : static_cast<int>(above) + 1);
    const int fadeBottom = below <= 0.0f ? 0 : (below >= cfg::kTodoFadePx ? cfg::kTodoFadePx : static_cast<int>(below) + 1);
    p.setVerticalFade(cfg::kTodoListTop, cfg::kTodoListBottom, fadeTop, fadeBottom);
    const int scrollPx = static_cast<int>(std::floor(scroll_));
    for (int i = 0; i < rowCount_; ++i) {
      const Row& r = rows_[i];
      const int top = cfg::kTodoListTop + r.y - scrollPx;
      if (top + r.h <= cfg::kTodoListTop || top >= cfg::kTodoListBottom) continue;
      drawRow(c, p, r, top, now);
    }
    p.clearVerticalFade();
    p.setClip(c.bounds());
    drawScrollbar(p);
  }
  drawStatus(c, p, now);
  return c.bounds();
}

void TodoScreen::drawHeader(Canvas& c, Painter& p) {
  static_cast<void>(p);
  centerText(c, fontHeading(), cfg::kTodoHeadingBaseline, "MY TASKS", colEye(), 255, 3);
  if (!link_ || rowCount_ == 0) return;
  const int active = link_->state().activeCount();
  char line[40];
  if (active == 0) std::snprintf(line, sizeof(line), "All done");
  else if (active == 1) std::snprintf(line, sizeof(line), "1 task left");
  else std::snprintf(line, sizeof(line), "%d tasks left", active);
  centerText(c, fontSmall(), cfg::kTodoCountBaseline, line, colDim(), 255);
}

void TodoScreen::dueLabel(int64_t due, char* out, int cap, bool& overdue, bool& today) const {
  overdue = today = false;
  out[0] = '\0';
  if (!link_ || !link_->hasTime() || due == 0) return;
  const int64_t tz = static_cast<int64_t>(link_->tzOffsetMinutes()) * 60000;
  const int64_t day = floorDiv(link_->unixNowMs(lastNowMs_) + tz, kDayMs);
  const int64_t dueDay = floorDiv(due + tz, kDayMs);
  static const char* const kWeekdays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  static const char* const kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  if (dueDay < day) {
    overdue = true;
    std::snprintf(out, static_cast<size_t>(cap), "Overdue");
  } else if (dueDay == day) {
    today = true;
    std::snprintf(out, static_cast<size_t>(cap), "Today");
  } else if (dueDay == day + 1) {
    std::snprintf(out, static_cast<size_t>(cap), "Tomorrow");
  } else if (dueDay < day + 7) {
    std::snprintf(out, static_cast<size_t>(cap), "%s", kWeekdays[(dueDay % 7 + 11) % 7]);  // 1970-01-01 = Thu
  } else {
    int y, m, d;
    civilFromDays(dueDay, y, m, d);
    std::snprintf(out, static_cast<size_t>(cap), "%d %s", d, kMonths[m - 1]);
  }
}

void TodoScreen::drawRow(Canvas& c, Painter& p, const Row& row, int top, uint32_t now) {
  const Rect clip{0, cfg::kTodoListTop, cfg::kDisplayWidth, cfg::kTodoListBottom};
  if (row.kind == RowKind::Section) {
    const int baseline = top + row.h - 12;
    const float fade = p.fadeAt(baseline - 6);
    const uint8_t a = static_cast<uint8_t>(255.0f * fade);
    const Font& f = fontSmall();
    const char* label = "COMPLETED";
    const int w = f.measure(label, 2);
    f.draw(c, static_cast<int>(kCx) - w / 2, baseline, label, colDim(), a, clip, 2);
    const float ly = static_cast<float>(baseline - 6);
    p.line(static_cast<float>(cfg::kTodoCardLeft + 16), ly, kCx - w / 2.0f - 12.0f, ly, 1.0f, colDim(), 90);
    p.line(kCx + w / 2.0f + 12.0f, ly, static_cast<float>(cfg::kTodoCardRight - 16), ly, 1.0f, colDim(), 90);
    return;
  }
  const TodoTask& t = link_->state().tasks[row.task];
  const float x0 = static_cast<float>(cfg::kTodoCardLeft);
  const float w = static_cast<float>(cfg::kTodoCardRight - cfg::kTodoCardLeft);
  const float h = static_cast<float>(cfg::kTodoCardHeight);
  const float y0 = static_cast<float>(top);
  const int rowIndex = static_cast<int>(&row - rows_);
  const bool pressed = down_ && !dragging_ && !horizontal_ && pressRow_ == rowIndex &&
                       now - downMs_ >= cfg::kTodoPressHighlightMs;
  p.fillRoundRect(x0, y0, w, h, 16.0f, pressed ? colCardPressed() : colCard());

  // Checkbox: ring in the priority color, filled with a check when done.
  const Color prio = t.priority == TaskPriority::High ? colHigh() : (t.priority == TaskPriority::Low ? colLow() : colEye());
  const float bx = x0 + 26.0f, by = y0 + h / 2.0f, br = 11.0f;
  float fill = t.completed ? 1.0f : 0.0f;
  if (animStartMs_ && std::strcmp(animId_, t.id) == 0) {
    const float k = static_cast<float>(now - animStartMs_) / static_cast<float>(cfg::kTodoCheckAnimMs);
    if (k < 1.0f) fill = t.completed ? ease::easeOutCubic(k) : 1.0f - ease::easeOutCubic(k);
  }
  const Color ring = t.completed ? colEye() : prio;
  p.strokeCircle(bx, by, br, 2.2f, ring, t.completed ? 150 : 255);
  if (fill > 0.01f) {
    p.fillCircle(bx, by, br * fill + 0.6f, colEye(), static_cast<uint8_t>(200.0f * fill + 55.0f));
    if (fill > 0.55f) drawCheck(p, bx, by, 13.0f, 2.4f, colCard(), static_cast<uint8_t>(255.0f * (fill - 0.55f) / 0.45f));
  }

  // Title (+ due date on a second line).
  char due[24];
  bool overdue = false, today = false;
  if (!t.completed) dueLabel(t.dueDate, due, sizeof(due), overdue, today);
  else due[0] = '\0';
  const int tx = static_cast<int>(x0) + 48;
  const bool high = t.priority == TaskPriority::High && !t.completed;
  const int maxW = cfg::kTodoCardRight - 16 - tx - (high ? 14 : 0);
  char title[proto::kMaxTitleBytes + 4];
  const Font& tf = fontTitle();
  tf.ellipsize(t.title, maxW, title, sizeof(title));
  const int titleBase = due[0] ? top + 24 : top + cfg::kTodoCardHeight / 2 + 9;
  const float fade = p.fadeAt(top + cfg::kTodoCardHeight / 2);
  const uint8_t a = static_cast<uint8_t>(255.0f * fade);
  const int endX = tf.draw(c, tx, titleBase, title, t.completed ? colDim() : colText(), a, clip);
  if (t.completed) {
    const float sy = static_cast<float>(titleBase) - 7.0f;
    p.line(static_cast<float>(tx) - 1.0f, sy, static_cast<float>(endX) + 1.0f, sy, 1.4f, colDim(), 200);
  }
  if (due[0]) {
    const Color dc = overdue ? colHigh() : (today ? colEye() : colDim());
    fontSmall().draw(c, tx, top + 43, due, dc, a, clip);
  }
  if (high) {
    const float ex = static_cast<float>(cfg::kTodoCardRight) - 18.0f;
    p.line(ex, by - 8.0f, ex, by + 2.0f, 3.0f, colHigh());
    p.fillCircle(ex, by + 8.0f, 1.9f, colHigh());
  }
}

void TodoScreen::drawEmpty(Canvas& c, Painter& p) {
  const bool synced = link_ && link_->state().hasSnapshot;
  if (synced) {
    p.strokeCircle(kCx, 166.0f, 24.0f, 2.6f, colEye());
    drawCheck(p, kCx, 166.0f, 26.0f, 3.0f, colEye(), 255);
    centerText(c, fontTitle(), 228, "All clear", colText(), 255);
    centerText(c, fontSmall(), 254, "Nothing left to do", colDim(), 255);
  } else {
    p.strokeCircle(kCx, 166.0f, 24.0f, 2.6f, colDim());
    p.line(kCx - 10.0f, 160.0f, kCx + 10.0f, 160.0f, 2.6f, colDim());
    p.line(kCx - 10.0f, 172.0f, kCx + 4.0f, 172.0f, 2.6f, colDim());
    centerText(c, fontTitle(), 228, "No tasks yet", colText(), 255);
    centerText(c, fontSmall(), 254, "Open the app on your iPhone", colDim(), 255);
  }
}

void TodoScreen::drawScrollbar(Painter& p) {
  const float maxS = maxScroll();
  if (maxS <= 0.0f) return;
  const float r = cfg::kSafeRadius - 2.0f;
  const float span = 0.62f;  // radians, centred on the right side
  p.arc(kCx, kCy, r, -span, span, 3.0f, colDim(), 70);
  const float view = static_cast<float>(cfg::kTodoListBottom - cfg::kTodoListTop);
  float frac = view / (view + maxS);
  if (frac < 0.18f) frac = 0.18f;
  const float len = 2.0f * span * frac;
  float pos = scroll_ / maxS;
  if (pos < 0.0f) pos = 0.0f;
  if (pos > 1.0f) pos = 1.0f;
  const float a0 = -span + (2.0f * span - len) * pos;
  p.arc(kCx, kCy, r, a0, a0 + len, 3.0f, colEye(), 220);
}

void TodoScreen::drawStatus(Canvas& c, Painter& p, uint32_t now) {
  if (!link_) return;
  char text[40];
  Color dot = colDim();
  uint8_t dotAlpha = 255;
  const TodoState& s = link_->state();
  switch (link_->indicator()) {
    case SyncIndicator::Offline:
      if (s.pendingCount > 0) std::snprintf(text, sizeof(text), "Offline \xC2\xB7 %d to sync", s.pendingCount);
      else std::snprintf(text, sizeof(text), "%s", s.hasSnapshot ? "Offline" : "Not connected");
      break;
    case SyncIndicator::Connected:
      std::snprintf(text, sizeof(text), "Connected");
      dot = colEye();
      break;
    case SyncIndicator::Syncing: {
      std::snprintf(text, sizeof(text), "Syncing\xE2\x80\xA6");
      dot = colEye();
      const float ph = static_cast<float>(now % 900) / 900.0f;
      dotAlpha = static_cast<uint8_t>(110.0f + 145.0f * (0.5f + 0.5f * std::cos(ph * 6.2831853f)));
      break;
    }
    case SyncIndicator::Synced:
      std::snprintf(text, sizeof(text), "%s", s.pendingCount > 0 ? "Syncing\xE2\x80\xA6" : "Synced");
      dot = s.pendingCount > 0 ? colEye() : colOk();
      break;
    case SyncIndicator::Error:
      std::snprintf(text, sizeof(text), "Storage error");
      dot = colHigh();
      break;
  }
  const Font& f = fontSmall();
  const int tw = f.measure(text);
  const float pillW = static_cast<float>(tw) + 40.0f;
  const float pillH = 26.0f;
  const float px = kCx - pillW / 2.0f;
  const float py = static_cast<float>(cfg::kTodoStatusBaseline) - 18.0f;
  p.fillRoundRect(px, py, pillW, pillH, pillH / 2.0f, colCard());
  p.fillCircle(px + 15.0f, py + pillH / 2.0f, 4.0f, dot, dotAlpha);
  f.draw(c, static_cast<int>(px) + 26, cfg::kTodoStatusBaseline, text, colDim(), 255, c.bounds());
}

void TodoScreen::describe(ScreenDebugInfo& info) const {
  info.state = "todo";
  info.emotion = "-";
  info.animation = dragging_ ? "drag" : (std::fabs(velocity_) > 0.0f ? "fling" : "idle");
  info.touchDown = down_;
  info.touchX = lastX_;
  info.touchY = lastY_;
}

}  // namespace re
