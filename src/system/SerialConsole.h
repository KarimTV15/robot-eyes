// Text command parsing shared by the ESP32 Serial console, the emulator's
// stdin console and the emulator keyboard shortcuts. No heap allocation.
#pragma once

#include <cstdint>

#include "../common/Types.h"
#include "app_config.h"

namespace re {

enum class CommandType : uint8_t {
  None = 0,
  Help,
  Emotion,
  Look,
  Blink,
  Sleep,
  Wake,
  Demo,
  Fps,
  Status,
  Reset,
  Overlay,
  ShowTodo,   // todo
  ShowEyes,   // eyes
  Tasks,      // tasks: print the robot's task list
  Ble,        // ble: link status
  Toggle,     // toggle <n>: complete/reopen task n (as listed by 'tasks')
  ShowDashboard,  // dash
  ShowMusic,      // music
  ShowBluetooth,  // bt
  ShowDevice,     // device
  Media,          // media [play|pause|toggle|next|prev]: status or command
  Anim,           // anim <name>: play one idle animation
  Drink,          // drink [now|off|<minutes>]: drink reminder status / show / interval
};

enum class MediaAction : uint8_t { Status = 0, Play, Pause, Toggle, Next, Prev };

enum class OverlayMode : uint8_t { Off = 0, Fps, Debug, ToggleFps, ToggleDebug };

struct Command {
  CommandType type = CommandType::None;
  Emotion emotion = Emotion::Neutral;
  float x = 0.0f;
  float y = 0.0f;
  OverlayMode overlay = OverlayMode::Off;
  int index = 0;
  MediaAction media = MediaAction::Status;
  char name[16] = {};  // anim <name>
  uint32_t minutes = 0;  // drink <minutes> (0 = off)
};

// Parses one command line (case-insensitive). Returns false and writes a
// helpful message into err on invalid input. Empty lines return false with
// an empty error.
bool parseCommand(const char* line, Command& out, char* err, int errLen);

// Text of the "help" command.
const char* commandHelpText();

// Collects characters into lines (handles CR/LF, backspace, overflow).
class SerialConsole {
 public:
  // Returns true when a complete line is available via line().
  bool feed(char c);
  const char* line() const { return line_; }

 private:
  char buf_[cfg::kConsoleLineMax + 1] = {};
  char line_[cfg::kConsoleLineMax + 1] = {};
  int len_ = 0;
  bool overflow_ = false;
};

}  // namespace re
