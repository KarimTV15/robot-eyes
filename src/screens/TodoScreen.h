// The robot's to-do list ("Aufgaben"): the last synchronized tasks, designed
// for the round 360x360 display. A dashboard section: the "Übersicht" pill
// or a horizontal swipe goes back to the dashboard. Reads from RobotLink (which owns the data and the
// synchronization); tapping a task completes / reopens it.
#pragma once

#include <cstdint>

#include "../sync/RobotLink.h"
#include "../ui/Painter.h"
#include "../ui/Theme.h"
#include "BaseScreen.h"
#include "protocol_config.h"

namespace re {

class TodoScreen : public BaseScreen {
 public:
  TodoScreen() = default;

  void setLink(RobotLink* link) { link_ = link; }
  RobotLink* link() const { return link_; }

  const char* name() const override { return "todo"; }
  void onEnter(uint32_t now) override;
  void handleTouch(const TouchSample& sample, uint32_t now) override;
  void update(uint32_t now) override;
  Rect render(Canvas& canvas, bool forceFull) override;
  float backlightLevel() const override;
  void describe(ScreenDebugInfo& info) const override;
  ScreenId takeNavigation() override {
    ScreenId n = nav_;
    nav_ = ScreenId::None;
    return n;
  }
  int navigationDirection() const override { return navDir_; }
  void suppressInputUntilRelease() override { suppress_ = true; }

  // Rebuilds the list if the data changed (also when the screen is hidden).
  void refresh() {
    if (link_ && link_->contentVersion() != builtVersion_) rebuild();
  }

  // Keyboard / console / tests.
  void scrollRows(int rows);
  // Toggles the n-th task in display order (0-based). Returns false if none.
  bool toggleDisplayed(int n, uint32_t now);
  int displayedTaskCount() const { return taskRows_; }
  // Task index (into link state) of the n-th displayed task, or -1.
  int displayedTask(int n) const;
  float scroll() const { return scroll_; }
  float maxScroll() const;
  bool settled() const;

 private:
  enum class RowKind : uint8_t { Task, Section };
  struct Row {
    RowKind kind;
    uint8_t task;  // index into the link's TodoState
    int y;         // top, in list content coordinates
    int h;
  };

  void rebuild();
  int hitRow(int x, int y) const;
  void toggleRow(int row, uint32_t now);
  void drawHeader(Canvas& c, Painter& p);
  void drawRow(Canvas& c, Painter& p, const Row& row, int top, uint32_t now);
  void drawEmpty(Canvas& c, Painter& p);
  void drawScrollbar(Painter& p);
  void drawStatus(Canvas& c, Painter& p, uint32_t now);
  void dueLabel(int64_t due, char* out, int cap, bool& overdue, bool& today) const;
  uint32_t viewKey(uint32_t now) const;

  RobotLink* link_ = nullptr;
  ScreenId nav_ = ScreenId::None;
  int navDir_ = 0;
  bool backDown_ = false;  // finger went down on the "Übersicht" pill

  // rows in display order
  Row rows_[proto::kMaxTasks + 1] = {};
  int rowCount_ = 0;
  int taskRows_ = 0;
  int contentHeight_ = 0;
  uint32_t builtVersion_ = 0;
  uint32_t ownVersion_ = 0;     // content version after our own toggle
  uint32_t resortAtMs_ = 0;     // rebuild order at this time (0 = none)

  // toggle animation
  char animId_[proto::kIdLength + 1] = {};
  uint32_t animStartMs_ = 0;

  // scrolling
  float scroll_ = 0.0f;
  float velocity_ = 0.0f;  // px/s in scroll units
  bool hasTarget_ = false;
  float target_ = 0.0f;
  uint32_t lastUpdateMs_ = 0;

  // touch
  bool down_ = false;
  bool suppress_ = false;
  bool dragging_ = false;
  bool horizontal_ = false;
  int startX_ = 0, startY_ = 0;
  int lastX_ = 0, lastY_ = 0;
  uint32_t downMs_ = 0;
  uint32_t lastMoveMs_ = 0;
  float dragStartScroll_ = 0.0f;
  int pressRow_ = -1;
  uint32_t lastTouchMs_ = 0;

  // redraw tracking
  uint32_t lastKey_ = 0;
  bool hasDrawn_ = false;
  uint32_t lastNowMs_ = 0;
};

}  // namespace re
