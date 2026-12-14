// Screen interface: the eyes, the dashboard and its sections (music, tasks,
// Bluetooth, device status) all implement it.
#pragma once

#include <cstdint>

#include "../common/Canvas.h"
#include "../common/IOutput.h"
#include "../common/Types.h"
#include "../eyes/EyeShape.h"
#include "../system/SerialConsole.h"

namespace re {

// Screens the App can navigate between.
enum class ScreenId : uint8_t { None = 0, Eyes, Dashboard, Todo, Music, Bluetooth, Device };

// How deep a screen sits: eyes (0) -> dashboard (1) -> sections (2).
inline int screenDepth(ScreenId id) {
  return id == ScreenId::Eyes ? 0 : (id == ScreenId::Dashboard ? 1 : 2);
}

struct ScreenDebugInfo {
  const char* emotion = "";
  const char* state = "";
  const char* animation = "";
  Vec2 gaze;
  Vec2 gazeTarget;
  bool touchDown = false;
  int touchX = 0;
  int touchY = 0;
  bool hasFrame = false;
  FrameState frame;
};

class BaseScreen {
 public:
  virtual ~BaseScreen() = default;

  virtual const char* name() const = 0;
  virtual void onEnter(uint32_t now) { static_cast<void>(now); }
  virtual void onExit(uint32_t now) { static_cast<void>(now); }

  // Raw (already transformed) touch sample; called at the touch poll rate.
  virtual void handleTouch(const TouchSample& sample, uint32_t now) = 0;
  // Advance logic and animation; called once per frame.
  virtual void update(uint32_t now) = 0;
  // Render what changed. Returns the dirty region (empty = nothing to show).
  virtual Rect render(Canvas& canvas, bool forceFull) = 0;

  // Console commands not handled by the App. Return true if handled.
  virtual bool handleCommand(const Command& cmd, uint32_t now, IOutput& out) {
    static_cast<void>(cmd);
    static_cast<void>(now);
    static_cast<void>(out);
    return false;
  }

  virtual float backlightLevel() const { return 1.0f; }
  virtual bool wantsLowFrameRate() const { return false; }
  virtual void describe(ScreenDebugInfo& info) const { static_cast<void>(info); }

  // Navigation request raised by a gesture (taken once by the App).
  virtual ScreenId takeNavigation() { return ScreenId::None; }
  // Slide direction for the navigation just taken: -1 = content moves left,
  // +1 = right, 0 = the App decides from the screen depth.
  virtual int navigationDirection() const { return 0; }
  // Ignore the finger that is still down after a screen change.
  virtual void suppressInputUntilRelease() {}
};

}  // namespace re
