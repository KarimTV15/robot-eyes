// To-do screen: rendering (golden images), navigation, touch interaction and
// the console commands - with the real App, RobotLink and a simulated iPhone.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "config.h"
#include "hardware/desktop/SimBle.h"
#include "media/SimMediaSource.h"
#include "support/SimHarness.h"
#include "test_framework.h"
#include "ui/Font.h"

#ifdef _WIN32
#include <direct.h>
#define RE_MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define RE_MKDIR(p) mkdir(p, 0755)
#endif

using namespace re;

namespace {

constexpr int W = cfg::kDisplayWidth;
constexpr int H = cfg::kDisplayHeight;

// The App plus the to-do world. Big parts live on the heap (test only).
struct TodoHarness {
  explicit TodoHarness(bool attach = true, bool loadSample = true) : sim(42, false) {
    mem = std::make_unique<RobotLinkMemory>();
    robot = std::make_unique<RobotLink>(*mem, store);
    robot->begin(sim.now(), 0x1234u);
    link = std::make_unique<SimBleLink>(*robot);
    phone = std::make_unique<SimPhone>(0xBEEFu);
    if (loadSample) phone->loadSample(sim.now());
    if (attach) sim.app->attachTodo(robot.get());
    sim.app->attachMedia(&media);
  }
  void run(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 4) {
      sim.clock.advanceMs(4);
      link->pump(sim.now(), 64);
      phone->update(sim.now());
      media.update(sim.now());
      sim.app->tick();
    }
  }
  void connectAndSync() {
    phone->connect(*link, 185, sim.now());
    for (int i = 0; i < 500 && !phone->inSync(); ++i) run(10);
  }
  // Fast horizontal swipe through the centre.
  void swipe(int x0, int x1, int y = 200) {
    sim.press(x0, y);
    run(20);
    const int steps = 8;
    for (int i = 1; i <= steps; ++i) {
      sim.move(x0 + (x1 - x0) * i / steps, y);
      run(16);
    }
    sim.release();
    run(60);
  }
  void tapAt(int x, int y) {
    sim.press(x, y);
    run(90);
    sim.release();
    run(40);
  }
  ScreenId screen() const { return sim.app->activeScreen(); }

  test::SimHarness sim;
  MemoryFileStore store;
  std::unique_ptr<RobotLinkMemory> mem;
  std::unique_ptr<RobotLink> robot;
  std::unique_ptr<SimBleLink> link;
  std::unique_ptr<SimPhone> phone;
  SimMediaSource media;
};

void ensureDir(const std::string& d) { RE_MKDIR(d.c_str()); }

void compareTodoGolden(const std::string& name, const std::vector<uint16_t>& fb) {
  ensureDir(tf::outputDir());
  const std::string actual = std::string(tf::outputDir()) + "/" + name + ".png";
  writePngRGB565(actual.c_str(), fb.data(), W, H);
  const std::string golden = std::string(tf::goldenDir()) + "/" + name + ".png";
  if (tf::updateGolden()) {
    ensureDir(tf::goldenDir());
    CHECK_MSG(writePngRGB565(golden.c_str(), fb.data(), W, H), "cannot write %s", golden.c_str());
    std::printf("    updated golden %s\n", golden.c_str());
    return;
  }
  std::vector<uint8_t> ref;
  int w = 0, h = 0;
  if (!readPngRGB(golden.c_str(), ref, w, h)) {
    CHECK_MSG(false, "missing golden image %s (review %s, then run with --update-golden)", golden.c_str(),
              actual.c_str());
    return;
  }
  REQUIRE(w == W && h == H);
  int bad = 0;
  for (int i = 0; i < W * H; ++i) {
    uint8_t r, g, b;
    unpackRGB565(fb[static_cast<size_t>(i)], r, g, b);
    const size_t k = static_cast<size_t>(i) * 3;
    const int d = std::abs(ref[k] - r) + std::abs(ref[k + 1] - g) + std::abs(ref[k + 2] - b);
    if (d > 40) ++bad;
  }
  CHECK_MSG(bad <= W * H / 400, "%s differs from golden in %d pixels (see %s)", name.c_str(), bad, actual.c_str());
}

// Nothing may be drawn outside the round display.
void checkInsideCircle(const std::vector<uint16_t>& fb, const char* name) {
  int outside = 0;
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      const float dx = x + 0.5f - cfg::kDisplayCenterX, dy = y + 0.5f - cfg::kDisplayCenterY;
      if (dx * dx + dy * dy > 180.0f * 180.0f && fb[static_cast<size_t>(y) * W + x] != 0) ++outside;
    }
  CHECK_MSG(outside == 0, "%s: %d pixels outside the round display", name, outside);
}

// Number of "bright" pixels in a band (text / UI present?).
int litPixels(const std::vector<uint16_t>& fb, int y0, int y1, int minLevel = 120) {
  int n = 0;
  for (int y = y0; y < y1; ++y)
    for (int x = 0; x < W; ++x) {
      uint8_t r, g, b;
      unpackRGB565(fb[static_cast<size_t>(y) * W + x], r, g, b);
      if (r > minLevel || g > minLevel || b > minLevel) ++n;
    }
  return n;
}

}  // namespace

// ------------------------------------------------------------- rendering --
TEST_CASE("rendering", visual_todo_list_states) {
  TodoHarness h;
  h.connectAndSync();
  h.sim.cmd("todo");
  h.run(800);
  REQUIRE(h.screen() == ScreenId::Todo);
  checkInsideCircle(h.sim.fb, "todo_list");
  CHECK(litPixels(h.sim.fb, 30, 100) > 150);  // back pill, heading, count
  CHECK(litPixels(h.sim.fb, 100, 296) > 800); // task titles
  compareTodoGolden("todo_list", h.sim.fb);

  h.sim.app->todo().scrollRows(4);
  h.run(900);
  CHECK(h.sim.app->todo().scroll() > 100.0f);
  checkInsideCircle(h.sim.fb, "todo_scrolled");
  compareTodoGolden("todo_scrolled", h.sim.fb);

  // Offline with a change made on the robot that still has to reach the phone.
  h.phone->disconnect(h.sim.now());
  h.sim.app->todo().scrollRows(-10);
  h.run(600);
  h.sim.cmd("toggle 2");
  h.run(900);
  CHECK(h.robot->state().pendingCount == 1);
  compareTodoGolden("todo_offline_pending", h.sim.fb);
}

TEST_CASE("rendering", visual_todo_empty_and_never_synced) {
  {
    TodoHarness h(true, false);
    h.sim.cmd("todo");
    h.run(800);
    checkInsideCircle(h.sim.fb, "todo_never_synced");
    compareTodoGolden("todo_never_synced", h.sim.fb);
  }
  {
    TodoHarness h(true, false);
    h.connectAndSync();  // an empty list, synchronized
    h.sim.cmd("todo");
    h.run(800);
    CHECK(h.robot->state().hasSnapshot);
    compareTodoGolden("todo_empty", h.sim.fb);
  }
}

TEST_CASE("rendering", visual_todo_large_list) {
  TodoHarness h(true, false);
  h.phone->loadMany(proto::kMaxTasks, h.sim.now());
  h.connectAndSync();
  REQUIRE(h.robot->state().count == proto::kMaxTasks);
  h.sim.cmd("todo");
  h.run(800);
  h.sim.app->todo().scrollRows(200);  // to the very end
  h.run(2000);
  CHECK_NEAR(h.sim.app->todo().scroll(), h.sim.app->todo().maxScroll(), 1.0);
  checkInsideCircle(h.sim.fb, "todo_large_end");
  compareTodoGolden("todo_large_end", h.sim.fb);
}

TEST_CASE("rendering", visual_pairing_passkey) {
  TodoHarness h;
  auto whitePixels = [&h]() {
    int n = 0;
    for (uint16_t c : h.sim.fb) {
      uint8_t r, g, b;
      unpackRGB565(c, r, g, b);
      if (r > 180 && g > 180) ++n;  // the eyes are blue, the passkey digits white
    }
    return n;
  };
  h.robot->onPasskey(482913, h.sim.now());
  h.run(100);
  checkInsideCircle(h.sim.fb, "pairing");
  compareTodoGolden("pairing_passkey", h.sim.fb);
  CHECK(whitePixels() > 500);
  h.robot->onPairingComplete(true, h.sim.now());
  h.run(200);
  CHECK(!h.robot->pairingActive());
  CHECK(whitePixels() == 0);  // overlay gone, eyes back
}

// ------------------------------------------------------------ navigation --
TEST_CASE("integration", swipe_right_opens_dashboard_then_tasks_and_back) {
  TodoHarness h;
  h.connectAndSync();
  CHECK(h.screen() == ScreenId::Eyes);
  h.swipe(90, 280);
  h.run(400);
  CHECK(h.screen() == ScreenId::Dashboard);
  CHECK(!h.sim.app->inTransition());
  // tap the "Aufgaben" tile
  const Rect r = DashboardScreen::tileRect(ui::Section::Tasks);
  h.tapAt((r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2);
  h.run(400);
  CHECK(h.screen() == ScreenId::Todo);
  // a horizontal swipe on a section goes back to the dashboard (either way)
  h.swipe(280, 90);
  h.run(400);
  CHECK(h.screen() == ScreenId::Dashboard);
  // the "Augen" button returns to the face
  const Rect e = DashboardScreen::eyesButtonRect();
  h.tapAt((e.x0 + e.x1) / 2, (e.y0 + e.y1) / 2);
  h.run(400);
  CHECK(h.screen() == ScreenId::Eyes);
  // the eyes are awake and do not fall asleep right after returning
  CHECK(h.sim.app->eyes().behavior().isAwake());
}

TEST_CASE("integration", swipe_left_on_eyes_opens_dashboard_and_glances) {
  TodoHarness h;
  h.swipe(280, 90);
  CHECK(h.sim.app->eyes().engine().gazeTarget().x < -0.9f);  // glance with the finger
  h.run(400);
  CHECK(h.screen() == ScreenId::Dashboard);
  // swipe on the dashboard: back to the eyes
  h.swipe(90, 280);
  h.run(400);
  CHECK(h.screen() == ScreenId::Eyes);
}

TEST_CASE("integration", section_back_pill_returns_to_dashboard) {
  TodoHarness h;
  const ScreenId sections[] = {ScreenId::Music, ScreenId::Todo, ScreenId::Bluetooth, ScreenId::Device};
  const char* cmds[] = {"music", "todo", "bt", "device"};
  for (int i = 0; i < 4; ++i) {
    h.sim.cmd(cmds[i]);
    h.run(400);
    CHECK(h.screen() == sections[i]);
    h.tapAt(180, 45);  // "Übersicht" pill
    h.run(400);
    CHECK_MSG(h.screen() == ScreenId::Dashboard, "back pill on %s", cmds[i]);
  }
}

TEST_CASE("integration", menu_returns_to_eyes_after_idle) {
  TodoHarness h;
  h.sim.cmd("device");
  h.run(400);
  REQUIRE(h.screen() == ScreenId::Device);
  h.run(cfg::kMenuIdleReturnMs + 1000);
  CHECK(h.screen() == ScreenId::Eyes);
}

TEST_CASE("integration", todo_not_available_without_sync_engine) {
  TodoHarness h(false);
  h.swipe(90, 280);
  h.run(400);
  CHECK(h.screen() == ScreenId::Dashboard);
  const Rect r = DashboardScreen::tileRect(ui::Section::Tasks);
  h.tapAt((r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2);
  h.run(400);
  CHECK(h.screen() == ScreenId::Dashboard);  // no list without a sync engine
  h.sim.out.text_.clear();
  h.sim.cmd("todo");
  CHECK(h.sim.out.text_.find("ERR") != std::string::npos);
}

TEST_CASE("integration", todo_swipe_while_asleep_wakes_first) {
  TodoHarness h;
  h.sim.cmd("sleep");
  h.run(6000);
  REQUIRE(h.sim.state() == BehaviorState::Sleeping);
  h.swipe(90, 280);
  h.run(400);
  CHECK(h.screen() == ScreenId::Eyes);  // the touch woke the robot instead
}

TEST_CASE("integration", todo_tap_completes_task_and_syncs_to_phone) {
  TodoHarness h;
  h.connectAndSync();
  h.sim.cmd("todo");
  h.run(600);
  const int k = h.sim.app->todo().displayedTask(0);
  REQUIRE(k >= 0);
  const std::string id = h.robot->state().tasks[k].id;
  const bool before = h.robot->state().tasks[k].completed;
  // first card: list top + half a card
  h.tapAt(180, cfg::kTodoListTop + cfg::kTodoCardHeight / 2);
  CHECK(h.robot->state().tasks[h.robot->state().find(id.c_str())].completed == !before);
  h.run(2500);
  CHECK(h.phone->find(id.c_str())->completed == !before);
  CHECK(h.robot->state().pendingCount == 0);
  // the completed task moved to the completed section
  CHECK(h.sim.app->todo().displayedTask(0) != h.robot->state().find(id.c_str()));
  // tapping again reopens it
  int pos = -1;
  for (int i = 0; i < h.sim.app->todo().displayedTaskCount(); ++i)
    if (h.sim.app->todo().displayedTask(i) == h.robot->state().find(id.c_str())) pos = i;
  REQUIRE(pos >= 0);
  h.sim.cmd("toggle 99");  // invalid number -> error, nothing changes
  CHECK(h.sim.out.text_.find("ERR no task 99") != std::string::npos);
  char cmd[32];
  std::snprintf(cmd, sizeof(cmd), "toggle %d", pos + 1);
  h.sim.cmd(cmd);
  h.run(2500);
  CHECK(h.phone->find(id.c_str())->completed == before);
}

TEST_CASE("integration", todo_drag_scrolls_without_toggling) {
  TodoHarness h(true, false);
  h.phone->loadMany(40, h.sim.now());
  h.connectAndSync();
  h.sim.cmd("todo");
  h.run(600);
  const uint32_t version = h.robot->contentVersion();
  h.sim.dragTo(180, 260, 180, 120, 200);
  h.sim.release();
  h.run(1500);
  CHECK(h.sim.app->todo().scroll() > 120.0f);
  CHECK(h.robot->contentVersion() == version);  // a drag never toggles a task
  CHECK(h.sim.app->todo().settled());
  // over-scroll at the top springs back
  h.sim.app->todo().scrollRows(-100);
  h.run(1500);
  h.sim.dragTo(180, 120, 180, 290, 150);
  h.sim.release();
  h.run(1500);
  CHECK_NEAR(h.sim.app->todo().scroll(), 0.0, 0.5);
}

TEST_CASE("integration", todo_returns_to_eyes_after_idle) {
  TodoHarness h;
  h.sim.cmd("todo");
  h.run(1000);
  REQUIRE(h.screen() == ScreenId::Todo);
  h.run(cfg::kTodoIdleReturnMs + 1000);
  CHECK(h.screen() == ScreenId::Eyes);
  CHECK(h.sim.app->eyes().behavior().isAwake());
}

TEST_CASE("integration", todo_list_survives_disconnect_and_robot_restart) {
  TodoHarness h;
  h.connectAndSync();
  const int count = h.robot->state().count;
  h.phone->disconnect(h.sim.now());
  h.sim.cmd("todo");
  h.run(1000);
  CHECK(h.robot->state().count == count);
  CHECK(h.robot->indicator() == SyncIndicator::Offline);
  // restart: a new engine on the same storage shows the same list
  auto mem2 = std::make_unique<RobotLinkMemory>();
  RobotLink robot2(*mem2, h.store);
  CHECK(robot2.begin(h.sim.now(), 99));
  CHECK(robot2.state().count == count);
  CHECK(robot2.state().hasSnapshot);
}

TEST_CASE("integration", todo_console_commands) {
  TodoHarness h;
  h.connectAndSync();
  h.sim.out.text_.clear();
  h.sim.cmd("tasks");
  CHECK(h.sim.out.text_.find("Einkaufen gehen") != std::string::npos);
  CHECK(h.sim.out.text_.find("synchronized list") != std::string::npos);
  h.sim.out.text_.clear();
  h.sim.cmd("ble");
  CHECK(h.sim.out.text_.find("sync: synced") != std::string::npos);
  h.sim.out.text_.clear();
  h.sim.cmd("toggle abc");
  CHECK(h.sim.out.text_.find("ERR") != std::string::npos);
  h.sim.cmd("todo");
  h.run(500);
  CHECK(h.screen() == ScreenId::Todo);
  h.sim.cmd("emo happy");  // eyes command on the list: back to the eyes
  h.run(500);
  CHECK(h.screen() == ScreenId::Eyes);
  CHECK(h.sim.emotion() == Emotion::Happy);
}

TEST_CASE("unit", fonts_are_sorted_and_cover_the_ui_text) {
  const Font* fonts[] = {&fontTitle(), &fontSmall(), &fontHeading(), &fontDigits()};
  for (const Font* f : fonts) {
    CHECK(f->glyph(' ').codepoint == ' ');
    CHECK(f->glyph('0').codepoint == '0');
    CHECK(f->glyph('9').codepoint == '9');
  }
  const Font* text[] = {&fontTitle(), &fontSmall(), &fontHeading()};
  for (const Font* f : text) {
    for (uint32_t cp : {uint32_t('A'), uint32_t('z'), uint32_t(0xE4), uint32_t(0xDF), uint32_t(0x2026), uint32_t(0x20AC)})
      CHECK_MSG(f->glyph(cp).codepoint == cp, "missing U+%04X", static_cast<unsigned>(cp));
    // unsupported characters fall back instead of crashing
    CHECK(f->measure("\xF0\x9F\x98\x80 emoji") > 0);
    char out[16];
    CHECK(f->ellipsize("A very long title that does not fit", 80, out, sizeof(out)));
    CHECK(f->measure(out) <= 80);
  }
}

// ------------------------------------------------------------ dashboard --
TEST_CASE("rendering", visual_dashboard_and_sections) {
  TodoHarness h;
  h.connectAndSync();
  struct Shot {
    const char* cmd;
    const char* golden;
  };
  const Shot shots[] = {{"dash", "dashboard"}, {"bt", "bluetooth"}, {"device", "device"}, {"music", "music_paused"}};
  for (const Shot& s : shots) {
    h.sim.cmd("dash");
    h.run(400);
    h.sim.cmd(s.cmd);
    h.run(600);
    checkInsideCircle(h.sim.fb, s.golden);
    compareTodoGolden(s.golden, h.sim.fb);
  }
  // long names are shortened, nothing leaves the circle
  h.media.nextVariant();
  h.run(200);
  checkInsideCircle(h.sim.fb, "music_long");
  compareTodoGolden("music_long_names", h.sim.fb);
  // no media at all: the honest empty state, no controls
  h.media.setConnected(false);
  h.run(200);
  compareTodoGolden("music_unavailable", h.sim.fb);
}

TEST_CASE("integration", music_buttons_send_commands) {
  TodoHarness h;
  h.sim.cmd("music");
  h.run(500);
  REQUIRE(h.screen() == ScreenId::Music);
  MediaState s;
  h.media.snapshot(s);
  REQUIRE(!s.isPlaying());
  const Rect play = MusicScreen::buttonRect(MusicScreen::kPlayPause);
  h.tapAt((play.x0 + play.x1) / 2, (play.y0 + play.y1) / 2);
  h.media.snapshot(s);
  CHECK(s.isPlaying());
  const int track = h.media.trackIndex();
  const Rect next = MusicScreen::buttonRect(MusicScreen::kNext);
  h.tapAt((next.x0 + next.x1) / 2, (next.y0 + next.y1) / 2);
  CHECK(h.media.trackIndex() == (track + 1) % SimMediaSource::trackCount());
  const Rect prev = MusicScreen::buttonRect(MusicScreen::kPrev);
  h.tapAt((prev.x0 + prev.x1) / 2, (prev.y0 + prev.y1) / 2);
  CHECK(h.media.trackIndex() == track);
  // no media source available: the buttons are gone and do nothing
  h.media.setConnected(false);
  h.run(100);
  const uint32_t v = h.media.version();
  h.tapAt((play.x0 + play.x1) / 2, (play.y0 + play.y1) / 2);
  CHECK(h.media.version() == v);
  CHECK(h.screen() == ScreenId::Music);
  // console: status and commands
  h.media.setConnected(true);
  h.sim.out.text_.clear();
  h.sim.cmd("media");
  CHECK(h.sim.out.text_.find("source=simulated") != std::string::npos);
  h.sim.cmd("media next");
  CHECK(h.sim.out.text_.find("OK media command sent") != std::string::npos);
}
