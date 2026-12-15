#include <cstring>
#include <string>

#include "support/SimHarness.h"
#include "system/PerformanceMonitor.h"
#include "system/SerialConsole.h"
#include "test_framework.h"

using namespace re;

TEST_CASE("unit", console_parse_valid_commands) {
  Command c;
  char err[128];
  CHECK(parseCommand("help", c, err, sizeof(err)) && c.type == CommandType::Help);
  CHECK(parseCommand("EMO Love", c, err, sizeof(err)) && c.type == CommandType::Emotion && c.emotion == Emotion::Love);
  CHECK(parseCommand("  emo   happy  ", c, err, sizeof(err)) && c.emotion == Emotion::Happy);
  CHECK(parseCommand("look -1 0", c, err, sizeof(err)) && c.type == CommandType::Look);
  CHECK_NEAR(c.x, -1.0f, 1e-6);
  CHECK_NEAR(c.y, 0.0f, 1e-6);
  CHECK(parseCommand("LOOK 1 -1", c, err, sizeof(err)) && c.x == 1.0f && c.y == -1.0f);
  CHECK(parseCommand("look 0.25 -0.5", c, err, sizeof(err)) && c.x == 0.25f);
  const char* simple[] = {"blink", "sleep", "wake", "demo", "fps", "status", "reset", "Blink", "STATUS"};
  for (const char* s : simple) CHECK_MSG(parseCommand(s, c, err, sizeof(err)), "%s", s);
  CHECK(parseCommand("overlay debug", c, err, sizeof(err)) && c.overlay == OverlayMode::Debug);
}

TEST_CASE("unit", console_rejects_invalid_input) {
  Command c;
  char err[128];
  const char* bad[] = {"emo",          "emo grumpy",   "emo happy sad", "look",       "look 1",
                       "look a b",     "look 2 0",     "look 0 -1.5",   "look nan 0", "blink now",
                       "dance",        "overlay maybe", "look 1 1 1",   "emo asleep", "look 1e9 0"};
  for (const char* b : bad) {
    CHECK_MSG(!parseCommand(b, c, err, sizeof(err)), "'%s' accepted", b);
    CHECK_MSG(err[0] != '\0', "no error message for '%s'", b);
  }
  CHECK(!parseCommand("", c, err, sizeof(err)));
  CHECK(err[0] == '\0');  // empty line: no error
  CHECK(!parseCommand("   ", c, err, sizeof(err)));
  CHECK(!parseCommand(nullptr, c, err, sizeof(err)));
  // A very long line must not crash.
  std::string longLine(500, 'x');
  CHECK(!parseCommand(longLine.c_str(), c, err, sizeof(err)));
}

TEST_CASE("unit", serial_console_line_assembly) {
  SerialConsole sc;
  const char* input = "emo happy\r\n";
  int lines = 0;
  for (const char* p = input; *p; ++p)
    if (sc.feed(*p)) {
      ++lines;
      CHECK(std::strcmp(sc.line(), "emo happy") == 0);
    }
  CHECK(lines == 1);  // CRLF counts once
  // Backspace editing.
  const char* edit = "blinx\bk\n";
  for (const char* p = edit; *p; ++p)
    if (sc.feed(*p)) CHECK(std::strcmp(sc.line(), "blink") == 0);
  // Overflow is reported, not truncated into a valid command.
  for (int i = 0; i < cfg::kConsoleLineMax + 50; ++i) sc.feed('a');
  CHECK(sc.feed('\n'));
  CHECK(std::strcmp(sc.line(), "__overflow__") == 0);
}

TEST_CASE("unit", console_commands_drive_the_app) {
  test::SimHarness h(11);
  h.out.text_.clear();
  h.cmd("help");
  CHECK(h.out.text_.find("emo <name>") != std::string::npos);
  h.out.text_.clear();
  h.cmd("emo wink");
  CHECK(h.out.text_.find("OK emotion wink") != std::string::npos);
  h.run(50);
  CHECK(h.emotion() == Emotion::Wink);
  h.out.text_.clear();
  h.cmd("emo nope");
  CHECK(h.out.text_.find("ERR") == 0);
  h.out.text_.clear();
  h.run(1200);
  h.cmd("fps");
  CHECK(h.out.text_.find("current") != std::string::npos);
  CHECK(h.out.text_.find("average") != std::string::npos);
  CHECK(h.out.text_.find("min") != std::string::npos);
  CHECK(h.out.text_.find("render") != std::string::npos);
  h.out.text_.clear();
  h.cmd("status");
  const std::string& s = h.out.text_;
  CHECK(s.find("state:") != std::string::npos);
  CHECK(s.find("emotion: wink") != std::string::npos);
  CHECK(s.find("gaze:") != std::string::npos);
  CHECK(s.find("touch:") != std::string::npos);
  CHECK(s.find("backlight:") != std::string::npos);
  h.out.text_.clear();
  h.cmd("reset");
  h.run(50);
  CHECK(h.emotion() == Emotion::Neutral);
  h.cmd("overlay debug");
  CHECK(h.app->showDebug());
  h.cmd("overlay off");
  CHECK(!h.app->showDebug() && !h.app->showFps());
  h.out.text_.clear();
  h.cmd("anim wiggle");
  CHECK(h.out.text_.find("OK anim wiggle") != std::string::npos);
  h.run(300);
  CHECK(h.emotion() == Emotion::Happy);
  h.out.text_.clear();
  h.cmd("anim moonwalk");
  CHECK(h.out.text_.find("unknown animation") != std::string::npos);
  h.out.text_.clear();
  h.cmd("ble forget");
  CHECK(h.out.text_.find("ERR no stored Bluetooth pairings") == 0);
  h.out.text_.clear();
  h.cmd("ble nonsense");
  CHECK(h.out.text_.find("ERR") == 0);
  h.out.text_.clear();
  h.cmd("anim");
  CHECK(h.out.text_.find("ERR") == 0);
}

TEST_CASE("unit", performance_monitor_statistics) {
  PerformanceMonitor pm;
  pm.reset(0);
  uint64_t t = 0;
  for (int i = 0; i < 300; ++i) {  // 5 s at 60 fps, render 2 ms
    pm.frameStart(t);
    pm.renderDone(t + 2000);
    pm.frameEnd(t + 2500, true);
    t += 16667;
  }
  CHECK_NEAR(pm.currentFps(), 60.0f, 0.6);
  CHECK_NEAR(pm.averageFps(), 60.0f, 0.6);
  CHECK_NEAR(pm.frameTimeMs(), 16.667f, 0.01);
  CHECK_NEAR(pm.renderTimeMs(), 2.0f, 0.01);
  CHECK_NEAR(pm.presentTimeMs(), 0.5f, 0.01);
  for (int i = 0; i < 60; ++i) {  // one slow second at 30 fps
    pm.frameStart(t);
    pm.renderDone(t + 2000);
    pm.frameEnd(t + 2500, true);
    t += 33333;
  }
  CHECK(pm.minFps() < 40.0f);
  CHECK(pm.minFps() > 25.0f);
}

TEST_CASE("unit", console_parse_drink) {
  Command c;
  char err[128];
  CHECK(parseCommand("drink", c, err, sizeof(err)) && c.type == CommandType::Drink && c.index == 0);
  CHECK(parseCommand("DRINK now", c, err, sizeof(err)) && c.type == CommandType::Drink && c.index == 1);
  CHECK(parseCommand("drink 45", c, err, sizeof(err)) && c.index == 2 && c.minutes == 45);
  CHECK(parseCommand("drink 60", c, err, sizeof(err)) && c.index == 2 && c.minutes == 60);
  CHECK(parseCommand("drink off", c, err, sizeof(err)) && c.index == 2 && c.minutes == 0);
  CHECK(parseCommand("drink 1", c, err, sizeof(err)) && c.minutes == 1);
  const char* bad[] = {"drink 0", "drink 241", "drink -5", "drink 2.5", "drink soon", "drink now please"};
  for (const char* b : bad) {
    CHECK_MSG(!parseCommand(b, c, err, sizeof(err)), "%s accepted", b);
    CHECK_MSG(std::strstr(err, "usage: drink") != nullptr, "%s: %s", b, err);
  }
  CHECK(std::strstr(commandHelpText(), "drink now") != nullptr);
}
