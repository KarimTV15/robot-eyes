#include "SerialConsole.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "config.h"

namespace re {

namespace {

char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

bool eq(const char* a, const char* b) {
  while (*a && *b) {
    if (lower(*a) != lower(*b)) return false;
    ++a;
    ++b;
  }
  return *a == '\0' && *b == '\0';
}

void setErr(char* err, int errLen, const char* msg) {
  if (!err || errLen <= 0) return;
  std::snprintf(err, static_cast<size_t>(errLen), "%s", msg);
}

bool parseFloat(const char* s, float& out) {
  if (!s || !*s) return false;
  char* end = nullptr;
  float v = std::strtof(s, &end);
  if (end == s || *end != '\0') return false;
  if (std::isnan(v) || std::isinf(v)) return false;
  out = v;
  return true;
}

}  // namespace

const char* commandHelpText() {
  return "Commands (case-insensitive):\n"
         "  help              this list\n"
         "  emo <name>        neutral happy sad angry tired surprised love suspicious wink\n"
         "  look <x> <y>      gaze, x/y in -1..1 (x: -1 left, y: -1 up)\n"
         "  blink             blink once\n"
         "  sleep             fall asleep (developer; on the robot: double tap)\n"
         "  wake              wake up (developer; on the robot: double tap)\n"
         "  demo              run through all emotions\n"
         "  anim <name>       play an idle animation: look center doubleblink happy curious\n"
         "                    suspicious scan bounce sleepy user wink widen eyeroll wiggle\n"
         "                    daydream shy\n"
         "  fps               frame rate statistics\n"
         "  status            state, emotion, gaze, touch, memory, backlight\n"
         "  reset             reset to neutral, clear debug overrides\n"
         "  overlay <off|fps|debug>  on-screen overlays\n"
         "  eyes / dash       show the eyes / the dashboard\n"
         "  todo / music / bt / device   show a dashboard section\n"
         "  media [play|pause|toggle|next|prev]  phone music status or command\n"
         "  tasks             print the synchronized task list\n"
         "  toggle <n>        complete or reopen task n (number from 'tasks')\n"
         "  ble               Bluetooth link and sync status\n"
         "  ble forget        delete all stored pairings (pair the iPhone again)\n"
         "  drink             drink reminder status ('Trinkpause!')\n"
         "  drink now         show the drink reminder now\n"
         "  drink <min>|off   remind every <min> minutes (1..240), or switch off\n"
         "  wifi              Wi-Fi networks for album covers (robot only)\n"
         "  wifi add <name> [<password>]   store a network (max 3; also the iPhone hotspot)\n"
         "  wifi clear        forget all networks\n"
         "  spotify           Spotify cover status (robot only)\n"
         "  spotify set <client id> <refresh token>   from the setup page\n"
         "  spotify off       forget the Spotify login\n";
}

bool parseCommand(const char* line, Command& out, char* err, int errLen) {
  out = Command{};
  setErr(err, errLen, "");
  if (!line) return false;

  char buf[cfg::kConsoleLineMax + 1];
  std::snprintf(buf, sizeof(buf), "%s", line);
  const char* tok[5] = {};
  int n = 0;
  char* p = buf;
  while (*p && n < 5) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') *p++ = '\0';
    if (!*p) break;
    tok[n++] = p;
    while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') ++p;
  }
  while (*p) {  // detect extra tokens beyond the 5th
    if (*p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
      ++n;
      break;
    }
    ++p;
  }
  if (n == 0) return false;

  const char* cmd = tok[0];
  auto expectArgs = [&](int count, const char* usage) {
    if (n - 1 != count) {
      char msg[96];
      std::snprintf(msg, sizeof(msg), "usage: %s", usage);
      setErr(err, errLen, msg);
      return false;
    }
    return true;
  };

  if (eq(cmd, "help") || eq(cmd, "?")) {
    if (!expectArgs(0, "help")) return false;
    out.type = CommandType::Help;
    return true;
  }
  if (eq(cmd, "emo") || eq(cmd, "emotion")) {
    if (!expectArgs(1, "emo <name>   (try 'help')")) return false;
    Emotion e;
    if (!emotionFromName(tok[1], e)) {
      setErr(err, errLen,
             "unknown emotion. valid: neutral happy sad angry tired surprised love suspicious wink");
      return false;
    }
    out.type = CommandType::Emotion;
    out.emotion = e;
    return true;
  }
  if (eq(cmd, "look")) {
    if (!expectArgs(2, "look <x> <y>   with x,y in -1..1")) return false;
    float x, y;
    if (!parseFloat(tok[1], x) || !parseFloat(tok[2], y)) {
      setErr(err, errLen, "look: x and y must be numbers, e.g. 'look -1 0'");
      return false;
    }
    if (x < -1.0f || x > 1.0f || y < -1.0f || y > 1.0f) {
      setErr(err, errLen, "look: x and y must be within -1..1");
      return false;
    }
    out.type = CommandType::Look;
    out.x = x;
    out.y = y;
    return true;
  }
  struct Simple {
    const char* name;
    CommandType type;
  };
  static const Simple kSimple[] = {{"blink", CommandType::Blink}, {"sleep", CommandType::Sleep},
                                   {"wake", CommandType::Wake},   {"demo", CommandType::Demo},
                                   {"fps", CommandType::Fps},     {"status", CommandType::Status},
                                   {"reset", CommandType::Reset},   {"todo", CommandType::ShowTodo},
                                   {"eyes", CommandType::ShowEyes}, {"tasks", CommandType::Tasks},
                                   {"dash", CommandType::ShowDashboard},
                                   {"music", CommandType::ShowMusic}, {"bt", CommandType::ShowBluetooth},
                                   {"device", CommandType::ShowDevice}};
  for (const Simple& s : kSimple) {
    if (eq(cmd, s.name)) {
      if (n != 1) {
        char msg[64];
        std::snprintf(msg, sizeof(msg), "usage: %s   (no arguments)", s.name);
        setErr(err, errLen, msg);
        return false;
      }
      out.type = s.type;
      return true;
    }
  }
  if (eq(cmd, "toggle")) {
    if (!expectArgs(1, "toggle <n>   (task number from 'tasks')")) return false;
    float v;
    if (!parseFloat(tok[1], v) || v < 1.0f || v > 999.0f || v != static_cast<float>(static_cast<int>(v))) {
      setErr(err, errLen, "toggle: n must be a task number from 'tasks', e.g. 'toggle 2'");
      return false;
    }
    out.type = CommandType::Toggle;
    out.index = static_cast<int>(v);
    return true;
  }
  if (eq(cmd, "ble")) {
    out.type = CommandType::Ble;
    if (n == 1) return true;
    if (n == 2 && eq(tok[1], "forget")) {
      out.index = 1;
      return true;
    }
    setErr(err, errLen, "usage: ble [forget]");
    return false;
  }
  if (eq(cmd, "drink")) {
    out.type = CommandType::Drink;
    if (n == 1) return true;  // index 0: status
    const char* usage = "usage: drink [now|off|<minutes 1..240>]";
    if (n != 2) {
      setErr(err, errLen, usage);
      return false;
    }
    if (eq(tok[1], "now")) {
      out.index = 1;
      return true;
    }
    out.index = 2;
    if (eq(tok[1], "off")) {
      out.minutes = 0;
      return true;
    }
    float v;
    if (!parseFloat(tok[1], v) || v < 1.0f || v > static_cast<float>(cfg::kDrinkMaxIntervalMin) ||
        v != static_cast<float>(static_cast<int>(v))) {
      setErr(err, errLen, usage);
      return false;
    }
    out.minutes = static_cast<uint32_t>(v);
    return true;
  }
  if (eq(cmd, "anim")) {
    if (!expectArgs(1, "anim <name>   (e.g. 'anim wiggle', see 'help')")) return false;
    out.type = CommandType::Anim;
    std::snprintf(out.name, sizeof(out.name), "%s", tok[1]);
    return true;
  }
  if (eq(cmd, "media")) {
    out.type = CommandType::Media;
    if (n == 1) return true;
    if (n != 2) {
      setErr(err, errLen, "usage: media [play|pause|toggle|next|prev]");
      return false;
    }
    if (eq(tok[1], "play")) out.media = MediaAction::Play;
    else if (eq(tok[1], "pause")) out.media = MediaAction::Pause;
    else if (eq(tok[1], "toggle")) out.media = MediaAction::Toggle;
    else if (eq(tok[1], "next")) out.media = MediaAction::Next;
    else if (eq(tok[1], "prev")) out.media = MediaAction::Prev;
    else {
      setErr(err, errLen, "usage: media [play|pause|toggle|next|prev]");
      return false;
    }
    return true;
  }
  if (eq(cmd, "overlay")) {
    if (!expectArgs(1, "overlay <off|fps|debug>")) return false;
    if (eq(tok[1], "off")) out.overlay = OverlayMode::Off;
    else if (eq(tok[1], "fps")) out.overlay = OverlayMode::Fps;
    else if (eq(tok[1], "debug")) out.overlay = OverlayMode::Debug;
    else if (eq(tok[1], "togglefps")) out.overlay = OverlayMode::ToggleFps;
    else if (eq(tok[1], "toggledebug")) out.overlay = OverlayMode::ToggleDebug;
    else {
      setErr(err, errLen, "usage: overlay <off|fps|debug>");
      return false;
    }
    out.type = CommandType::Overlay;
    return true;
  }
  char msg[96];
  std::snprintf(msg, sizeof(msg), "unknown command '%.24s' - type 'help'", cmd);
  setErr(err, errLen, msg);
  return false;
}

bool SerialConsole::feed(char c) {
  if (c == '\r' || c == '\n') {
    if (len_ == 0 && !overflow_) return false;  // ignore empty lines / CRLF pairs
    buf_[len_] = '\0';
    if (overflow_) {
      std::snprintf(line_, sizeof(line_), "%s", "__overflow__");
    } else {
      std::memcpy(line_, buf_, static_cast<size_t>(len_) + 1);
    }
    len_ = 0;
    overflow_ = false;
    return true;
  }
  if (c == '\b' || c == 127) {
    if (len_ > 0) --len_;
    return false;
  }
  if (static_cast<unsigned char>(c) < 32) return false;
  if (len_ >= cfg::kConsoleLineMax) {
    overflow_ = true;
    return false;
  }
  buf_[len_++] = c;
  return false;
}

}  // namespace re
