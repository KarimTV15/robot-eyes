// Robot Eyes desktop emulator.
//
// Runs the exact same App / EyesScreen / renderer code as the ESP32 firmware,
// with a desktop window instead of the round LCD, the mouse instead of the
// touch panel and stdin instead of the serial console.
//
// This is a simulator of the application, not of the ESP32 hardware: it says
// nothing about the timing of the real chip.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#include <direct.h>
#define RE_MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define RE_MKDIR(p) mkdir(p, 0755)
#endif

#include "HostWindowFactory.h"
#include "config.h"
#include "hardware/desktop/DesktopFileStore.h"
#include "hardware/desktop/DesktopPlatform.h"
#include "hardware/desktop/DesktopSettings.h"
#include "hardware/desktop/SimBle.h"
#include "hardware/desktop/SoakDriver.h"
#include "hardware/desktop/WsBridge.h"
#include "system/App.h"
#include "media/SimMediaSource.h"

using namespace re;

namespace {

struct Options {
  int scale = 2;
  bool native = false;
  bool debug = false;
  bool fps = false;
  bool boot = true;
  bool hidden = false;
  uint32_t seed = 0;
  bool seedSet = false;
  int soakSeconds = 0;
  std::string screenshotDir;
  std::string commandFile;  // lines appended here are executed (scripted demos)
  std::string dataDir = "robot_data";
  bool todo = true;
  bool fresh = false;
  bool phone = true;        // built-in simulated iPhone
  int wsPort = 8765;        // virtual BLE bridge for the web app (0 = off)
};

void printUsage() {
  std::printf(
      "RobotEyesEmulator [options]\n"
      "  --scale N         initial window zoom (default 2 = 720x720)\n"
      "  --native          start in native 1:1 pixel mode\n"
      "  --debug           start with the debug overlay\n"
      "  --fps             start with the FPS counter\n"
      "  --no-boot         skip the boot animation\n"
      "  --seed N          random seed (default: time based)\n"
      "  --soak SECONDS    run automated random interactions, check invariants, then exit\n"
      "  --hidden          do not show the window (for --soak)\n"
      "  --screenshots DIR render every emotion / gaze direction to PNG files and exit\n"
      "  --command-file F  execute lines appended to file F (like stdin; also 'swipe left|right|up|down',\n"
      "                    'shot PATH.png', 'fault cut N', 'fault disconnect'), for scripted demos\n"
      "  --data DIR        folder for the robot's stored task list (default robot_data)\n"
      "  --fresh           start with an empty robot (nothing read or written on disk)\n"
      "  --no-todo         eyes only (no to-do screen, no simulated iPhone)\n"
      "  --no-phone        no built-in simulated iPhone (use the web app instead)\n"
      "  --ws-port N       virtual BLE bridge for the web app on ws://127.0.0.1:N (default 8765)\n"
      "  --no-bridge       disable the virtual BLE bridge\n"
      "  --help\n");
}

void printKeys() {
  std::printf(
      "Mouse: click = tap, double click = sleep / wake up (the only way), triple click = wink/love,\n"
      "       hold = long press, hold + move = eyes follow, fast drag = swipe, many clicks = angry\n"
      "Keys:  1 neutral 2 happy 3 sad 4 angry 5 tired 6 surprised 7 love 8 suspicious 9 wink\n"
      "       Space blink | arrows look | S sleep | W wake | D demo | F fps | F1 debug\n"
      "       R reset | N native 1:1 | P/F12 screenshot | H help | Esc quit\n"
      "       0 drink reminder now ('Trinkpause!', click the eyes = drink)\n"
      "Menu:  swipe left/right on the eyes = dashboard | G eyes/dashboard | T tasks | O music\n"
      "       C Bluetooth | V device | Left/Right (on a menu screen) back | Up/Down scroll the list\n"
      "Music (SIMULATION, not iPhone data): J play/pause | U next | Q previous | Y next test track\n"
      "       Z simulated phone music on/off\n"
      "To-do: click a task = complete / reopen\n"
      "       simulated iPhone: B in/out of range | A add task | X complete/reopen a task\n"
      "       M sample list | L large list | E empty list | I interrupt the next transfer\n"
      "Web app: connects to the virtual BLE robot (ws://127.0.0.1:8765); while it is attached the\n"
      "       built-in iPhone stays off. K drops the web app's BLE link.\n"
      "Console: type commands here (e.g. 'emo love', 'look -1 0', 'status', 'help')\n");
}

bool parseArgs(int argc, char** argv, Options& o) {
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto next = [&](const char* name) -> const char* {
      if (i + 1 >= argc) {
        std::fprintf(stderr, "missing value for %s\n", name);
        return nullptr;
      }
      return argv[++i];
    };
    if (a == "--scale") {
      const char* v = next("--scale");
      if (!v) return false;
      o.scale = std::atoi(v);
      if (o.scale < 1 || o.scale > 6) o.scale = 2;
    } else if (a == "--native") o.native = true;
    else if (a == "--debug") o.debug = true;
    else if (a == "--fps") o.fps = true;
    else if (a == "--no-boot") o.boot = false;
    else if (a == "--hidden") o.hidden = true;
    else if (a == "--seed") {
      const char* v = next("--seed");
      if (!v) return false;
      o.seed = static_cast<uint32_t>(std::strtoul(v, nullptr, 10));
      o.seedSet = true;
    } else if (a == "--soak") {
      const char* v = next("--soak");
      if (!v) return false;
      o.soakSeconds = std::atoi(v);
    } else if (a == "--command-file") {
      const char* v = next("--command-file");
      if (!v) return false;
      o.commandFile = v;
    } else if (a == "--screenshots") {
      const char* v = next("--screenshots");
      if (!v) return false;
      o.screenshotDir = v;
    } else if (a == "--data") {
      const char* v = next("--data");
      if (!v) return false;
      o.dataDir = v;
    } else if (a == "--fresh") o.fresh = true;
    else if (a == "--no-todo") o.todo = false;
    else if (a == "--no-phone") o.phone = false;
    else if (a == "--no-bridge") o.wsPort = 0;
    else if (a == "--ws-port") {
      const char* v = next("--ws-port");
      if (!v) return false;
      o.wsPort = std::atoi(v);
      if (o.wsPort < 0 || o.wsPort > 65535) o.wsPort = 0;
    }
    else if (a == "--help" || a == "-h") {
      printUsage();
      std::exit(0);
    } else {
      std::fprintf(stderr, "unknown option %s\n", a.c_str());
      printUsage();
      return false;
    }
  }
  return true;
}

// Lines typed on stdin, consumed by the main loop.
class StdinReader {
 public:
  void start() {
    std::thread([this] {
      std::string line;
      while (std::getline(std::cin, line)) {
        std::lock_guard<std::mutex> lock(m_);
        lines_.push_back(line);
      }
    }).detach();
  }
  bool pop(std::string& out) {
    std::lock_guard<std::mutex> lock(m_);
    if (lines_.empty()) return false;
    out = lines_.front();
    lines_.erase(lines_.begin());
    return true;
  }

 private:
  std::mutex m_;
  std::vector<std::string> lines_;
};

// Follows a text file like `tail -f`: every complete new line is a command.
class CommandFile {
 public:
  explicit CommandFile(std::string path) : path_(std::move(path)) {}
  bool active() const { return !path_.empty(); }
  bool pop(std::string& out, uint32_t nowMs) {
    if (!active()) return false;
    if (queue_.empty() && nowMs - lastPollMs_ >= 100) {
      lastPollMs_ = nowMs;
      poll();
    }
    if (queue_.empty()) return false;
    out = queue_.front();
    queue_.erase(queue_.begin());
    return true;
  }

 private:
  void poll() {
    std::FILE* f = std::fopen(path_.c_str(), "rb");
    if (!f) return;
    if (std::fseek(f, static_cast<long>(offset_), SEEK_SET) == 0) {
      char buf[1024];
      size_t n;
      while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        partial_.append(buf, n);
        offset_ += n;
      }
    }
    std::fclose(f);
    size_t nl;
    while ((nl = partial_.find('\n')) != std::string::npos) {
      std::string line = partial_.substr(0, nl);
      while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
      if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF) line.erase(0, 3);  // UTF-8 BOM
      if (!line.empty()) queue_.push_back(line);
      partial_.erase(0, nl + 1);
    }
  }
  std::string path_;
  size_t offset_ = 0;
  std::string partial_;
  std::vector<std::string> queue_;
  uint32_t lastPollMs_ = 0;
};

// A finger drag synthesized for scripted demos. It goes through DesktopTouch
// and the GestureRecognizer exactly like a mouse drag.
struct ScriptedSwipe {
  bool active = false;
  uint32_t start = 0;
  int x0 = 0, y0 = 0, dx = 0, dy = 0;
  static constexpr uint32_t kDurationMs = 220;
  bool begin(const std::string& dir, uint32_t now) {
    const int len = 140;
    dx = dy = 0;
    if (dir == "left") dx = -len;
    else if (dir == "right") dx = len;
    else if (dir == "up") dy = -len;
    else if (dir == "down") dy = len;
    else return false;
    x0 = static_cast<int>(cfg::kDisplayCenterX) - dx / 2;
    y0 = static_cast<int>(cfg::kDisplayCenterY) - dy / 2;
    start = now;
    active = true;
    return true;
  }
  // Returns true while the swipe owns the touch input.
  bool step(uint32_t now, DesktopTouch& touch) {
    if (!active) return false;
    const uint32_t t = now - start;
    if (t >= kDurationMs + 40) {
      active = false;
      return false;
    }
    if (t >= kDurationMs) {
      touch.set(false, x0 + dx, y0 + dy);
    } else {
      const float f = static_cast<float>(t) / kDurationMs;
      touch.set(true, x0 + static_cast<int>(dx * f), y0 + static_cast<int>(dy * f));
    }
    return true;
  }
};

// Simulated iPhone + BLE link + robot sync engine (same RobotLink code as the
// ESP32 firmware). Large objects are static: no heap use in the loop.
struct TodoWorld {
  explicit TodoWorld(IFileStore& s) : store(s), robot(mem(), s) { robot.setArtwork(&art()); }
  static RobotLinkMemory& mem() {
    static RobotLinkMemory m;
    return m;
  }
  static ArtworkStore& art() {
    static ArtworkMemory m;
    static ArtworkStore a(m);
    return a;
  }
  static SimPhone& phone() {
    static SimPhone p(0x5EED1234u);
    return p;
  }
  IFileStore& store;
  RobotLink robot;
  SimBleLink* link = nullptr;
  WsBridge* bridge = nullptr;  // virtual BLE robot for the web app
  bool webAttached = false;
  uint32_t seed = 0;
  bool phoneInRange = true;
  uint32_t lastDropMs = 0;
  uint32_t taskCounter = 0;

  void begin(uint32_t now, uint32_t rngSeed, bool withPhone, int wsPort) {
    seed = rngSeed;
    static SimBleLink l(robot);  // after robot exists
    link = &l;
    if (!robot.begin(now, seed)) std::printf("todo: stored list was unreadable - starting empty\n");
    phoneInRange = withPhone;
    if (withPhone) phone().loadSample(now);
    // Simulated iPhone answers nowPlaying with generated test covers (SIMULATION).
    phone().setCoverMode(SimCoverMode::TestPattern);
    if (wsPort > 0) {
      static WsBridge b(robot);
      if (b.listen(static_cast<uint16_t>(wsPort))) {
        bridge = &b;
        b.restartCtx = this;
        b.onRestart = [](void* ctx, uint32_t t) {
          auto* w = static_cast<TodoWorld*>(ctx);
          // Simulated reboot: everything in RAM is gone, the store remains.
          if (!w->robot.begin(t, w->seed ^ t)) std::printf("todo: stored list unreadable after restart\n");
          std::printf("bridge: robot restarted (simulated) - %d tasks restored from storage\n", w->robot.state().count);
        };
        std::printf("Virtual BLE robot for the web app: ws://127.0.0.1:%d (simulator)\n", wsPort);
      } else {
        std::printf("Virtual BLE bridge: port %d busy - web app simulator unavailable\n", wsPort);
      }
    }
  }
  // Keeps the phone connected while "in range" (the real app reconnects too).
  void update(uint32_t now) {
    if (bridge) {
      bridge->poll(now);
      const bool attached = bridge->clientOpen();
      if (attached != webAttached) {
        webAttached = attached;
        if (attached) {
          // One central at a time, as on the real robot: the built-in
          // iPhone leaves, the web app becomes the robot's peer.
          if (phone().connected()) phone().disconnect(now);
          robot.setTransport(bridge);
          std::printf("ble: built-in iPhone off while the web app is attached\n");
        } else {
          robot.setTransport(link);
          lastDropMs = now;
        }
      }
      if (webAttached) return;
    }
    link->pump(now, 64);
    const bool wasConnected = phone().connected();
    phone().update(now);
    if (wasConnected && !phone().connected()) {
      lastDropMs = now;
      std::printf("ble: connection lost\n");
    }
    if (phoneInRange && !phone().connected() && now - lastDropMs > 2000) {
      phone().connect(*link, 185, now);
      std::printf("ble: iPhone connected\n");
    }
  }
  void toggleRange(uint32_t now) {
    phoneInRange = !phoneInRange;
    if (!phoneInRange && phone().connected()) {
      phone().disconnect(now);
      lastDropMs = now;
    }
    std::printf("ble: iPhone %s\n", phoneInRange ? "in range (connecting...)" : "out of range");
  }
  void addTask(uint32_t now) {
    static const char* const kTitles[] = {"Take out the recycling", "Buy birthday present", "Renew passport",
                                          "Back up the laptop", "Call grandma", "Order filament",
                                          "Plan weekend hike", "Return library books"};
    const TaskPriority prios[] = {TaskPriority::Normal, TaskPriority::High, TaskPriority::Low};
    const uint32_t k = taskCounter++;
    phone().addTask(kTitles[k % 8], prios[k % 3], k % 2 ? SimPhone::kEpochBase + now + (k % 4) * 86400000LL : 0, now);
    std::printf("phone: added '%s'\n", kTitles[k % 8]);
  }
  void editTask(uint32_t now) {
    const PhoneTask* t = phone().pick(taskCounter++ * 2654435761u);
    if (!t) {
      std::printf("phone: no task to edit\n");
      return;
    }
    char id[40];
    std::snprintf(id, sizeof(id), "%s", t->id);
    const bool done = !t->completed;
    phone().setCompleted(id, done, now);
    std::printf("phone: %s '%s'\n", done ? "completed" : "reopened", t->title);
  }
};

class NullOutput : public IOutput {
 public:
  void write(const char*) override {}
};

size_t processMemoryBytes() {
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS_EX pmc = {};
  if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc)))
    return pmc.PrivateUsage;
#endif
  return 0;
}

std::string timestamp() {
  std::time_t t = std::time(nullptr);
  std::tm tmv{};
#ifdef _WIN32
  localtime_s(&tmv, &t);
#else
  localtime_r(&t, &tmv);
#endif
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y%m%d_%H%M%S", &tmv);
  return buf;
}

// Renders every emotion and gaze direction deterministically to PNG files.
int renderScreenshots(const std::string& dir) {
  RE_MKDIR(dir.c_str());
  ManualClock clock;
  NullOutput out;
  std::vector<uint16_t> fb(static_cast<size_t>(cfg::kDisplayWidth) * cfg::kDisplayHeight);
  DesktopTouch touch;
  Platform p;
  p.clock = &clock;
  p.touch = &touch;
  p.out = &out;
  App app(p, fb.data(), 1234);
  int written = 0;
  std::vector<std::vector<uint16_t>> frames;
  auto shot = [&](const char* name, const char* cmd1, const char* cmd2) {
    app.begin(false);
    app.eyes().engine().setAutoBlink(false);
    app.eyes().engine().setMicroMovements(false);
    if (cmd1) app.executeLine(cmd1);
    if (cmd2) app.executeLine(cmd2);
    for (int i = 0; i < 90; ++i) {  // 1.5 s at 60 fps
      clock.advanceMs(16);
      app.tick();
    }
    std::string path = dir + "/" + name + ".png";
    if (writePngRGB565(path.c_str(), fb.data(), cfg::kDisplayWidth, cfg::kDisplayHeight)) {
      std::printf("wrote %s\n", path.c_str());
      ++written;
    }
    frames.push_back(fb);
  };
  for (int i = 0; i < kPublicEmotionCount; ++i) {
    char cmd[32];
    std::snprintf(cmd, sizeof(cmd), "emo %s", emotionName(static_cast<Emotion>(i)));
    shot(emotionName(static_cast<Emotion>(i)), cmd, nullptr);
  }
  struct Dir {
    const char* name;
    const char* cmd;
  };
  const Dir dirs[] = {{"look_left", "look -1 0"},       {"look_right", "look 1 0"},
                      {"look_up", "look 0 -1"},         {"look_down", "look 0 1"},
                      {"look_up_left", "look -1 -1"},   {"look_up_right", "look 1 -1"},
                      {"look_down_left", "look -1 1"},  {"look_down_right", "look 1 1"}};
  for (const Dir& d : dirs) shot(d.name, d.cmd, nullptr);
  shot("sleeping", "sleep", nullptr);

  // Contact sheet: all frames at half resolution, 6 per row.
  const int cols = 6, cell = cfg::kDisplayWidth / 2;
  const int rows = static_cast<int>((frames.size() + cols - 1) / cols);
  std::vector<uint16_t> sheet(static_cast<size_t>(cols * cell) * rows * cell, 0x2104);
  for (size_t f = 0; f < frames.size(); ++f) {
    const int ox = static_cast<int>(f % cols) * cell, oy = static_cast<int>(f / cols) * cell;
    for (int y = 0; y < cell; ++y)
      for (int x = 0; x < cell; ++x)
        sheet[static_cast<size_t>(oy + y) * cols * cell + ox + x] =
            frames[f][static_cast<size_t>(y * 2) * cfg::kDisplayWidth + x * 2];
  }
  std::string sheetPath = dir + "/contact_sheet.png";
  if (writePngRGB565(sheetPath.c_str(), sheet.data(), cols * cell, rows * cell))
    std::printf("wrote %s\n", sheetPath.c_str());
  return written > 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  Options opt;
  if (!parseArgs(argc, argv, opt)) return 2;
  if (!opt.screenshotDir.empty()) return renderScreenshots(opt.screenshotDir);
  if (!opt.seedSet) opt.seed = static_cast<uint32_t>(std::time(nullptr));
  // Unbuffered output so tools reading a pipe (web app tests) see status lines at once.
  std::setvbuf(stdout, nullptr, _IONBF, 0);

  std::unique_ptr<IHostWindow> host = createHostWindow();
  if (!host->open("Robot Eyes Emulator", cfg::kDisplayWidth, cfg::kDisplayHeight, opt.scale,
                  !opt.hidden)) {
    std::fprintf(stderr, "could not open the emulator window\n");
    return 1;
  }
  host->setNativeScale(opt.native);

  DesktopBacklight backlight;
  DesktopDisplay display(cfg::kDisplayWidth, cfg::kDisplayHeight, host.get(), &backlight);
  DesktopTouch touch;
  DesktopClock clock;
  StdOutput stdOut;
  NullOutput nullOut;
  DesktopSystemInfo sys;
  std::vector<uint16_t> fb(static_cast<size_t>(cfg::kDisplayWidth) * cfg::kDisplayHeight);

  Platform p;
  p.display = &display;
  p.touch = &touch;
  p.backlight = &backlight;
  p.clock = &clock;
  p.out = opt.soakSeconds > 0 ? static_cast<IOutput*>(&nullOut) : &stdOut;
  p.system = &sys;
  // Drink reminder interval: kept in the data folder (in memory with --fresh).
  DesktopSettings settings(opt.fresh ? std::string() : opt.dataDir + "/settings.txt");
  p.settings = &settings;

  App app(p, fb.data(), opt.seed);

  // To-do list: robot sync engine + simulated iPhone over a simulated BLE link.
  static MemoryFileStore memoryStore;
  std::unique_ptr<DesktopFileStore> diskStore;
  IFileStore* store = &memoryStore;
  if (!opt.fresh) {
    diskStore.reset(new DesktopFileStore(opt.dataDir.c_str()));
    store = diskStore.get();
  }
  std::unique_ptr<TodoWorld> world;
  if (opt.todo) {
    world.reset(new TodoWorld(*store));
    world->begin(clock.millis(), opt.seed, opt.phone, opt.wsPort);
    app.attachTodo(&world->robot);
  }
  // Phone music: always the clearly labelled simulation on the desktop.
  static SimMediaSource simMedia;
  app.attachMedia(&simMedia);
  app.setShowDebug(opt.debug);
  app.setShowFps(opt.fps);
  app.begin(opt.boot);

  std::printf("Robot Eyes Emulator %s (%s backend, seed %u)\n", ROBOT_EYES_VERSION, host->backendName(), opt.seed);
  printKeys();

  StdinReader stdinReader;
  if (opt.soakSeconds == 0) stdinReader.start();
  CommandFile commandFile(opt.commandFile);
  if (commandFile.active()) {
    if (std::FILE* f = std::fopen(opt.commandFile.c_str(), "ab")) std::fclose(f);  // create it if missing
    // Start at the current end: earlier lines belong to an earlier session.
    std::string skip;
    while (commandFile.pop(skip, 100000)) {
    }
    std::printf("command file: %s\n", opt.commandFile.c_str());
  }
  ScriptedSwipe scriptedSwipe;

  SoakDriver soak(opt.seed ^ 0xA5A5A5A5u);
  const size_t memStart = processMemoryBytes();
  size_t memAfterWarmup = 0;
  uint32_t lastTitleMs = 0, lastReportMs = 0;
  int screenshotCounter = 0;
  float worstFps = 1000.0f;
  uint32_t lastLowFpsMs = 0;

  for (;;) {
    HostEvents ev;
    host->poll(ev);
    if (ev.quit) break;
    const uint32_t now = clock.millis();

    bool quit = false;
    const ScreenId active = app.activeScreen();
    const bool onTodo = active == ScreenId::Todo;
    const bool onEyes = active == ScreenId::Eyes;
    const char* back = active == ScreenId::Dashboard ? "eyes" : "dash";
    for (int i = 0; i < ev.keyCount; ++i) {
      static const char* kEmo[9] = {"neutral", "happy", "sad", "angry", "tired",
                                    "surprised", "love", "suspicious", "wink"};
      HostKey k = ev.keys[i];
      char cmd[48] = {};
      if (k >= HostKey::Num1 && k <= HostKey::Num9) {
        std::snprintf(cmd, sizeof(cmd), "emo %s", kEmo[static_cast<int>(k) - static_cast<int>(HostKey::Num1)]);
      } else {
        switch (k) {
          case HostKey::Space: std::snprintf(cmd, sizeof(cmd), "blink"); break;
          case HostKey::Num0: std::snprintf(cmd, sizeof(cmd), "drink now"); break;
          case HostKey::Left: std::snprintf(cmd, sizeof(cmd), "%s", onEyes ? "look -1 0" : back); break;
          case HostKey::Right: std::snprintf(cmd, sizeof(cmd), "%s", onEyes ? "look 1 0" : back); break;
          case HostKey::Up:
            if (onTodo) app.todo().scrollRows(-1);
            else if (onEyes) std::snprintf(cmd, sizeof(cmd), "look 0 -1");
            break;
          case HostKey::Down:
            if (onTodo) app.todo().scrollRows(1);
            else if (onEyes) std::snprintf(cmd, sizeof(cmd), "look 0 1");
            break;
          case HostKey::T:
            if (world) std::snprintf(cmd, sizeof(cmd), "%s", onTodo ? "dash" : "todo");
            else std::printf("to-do disabled (--no-todo)\n");
            break;
          case HostKey::G: std::snprintf(cmd, sizeof(cmd), "%s", onEyes ? "dash" : "eyes"); break;
          case HostKey::O: std::snprintf(cmd, sizeof(cmd), "music"); break;
          case HostKey::C: std::snprintf(cmd, sizeof(cmd), "bt"); break;
          case HostKey::V: std::snprintf(cmd, sizeof(cmd), "device"); break;
          case HostKey::J: std::snprintf(cmd, sizeof(cmd), "media toggle"); break;
          case HostKey::U: std::snprintf(cmd, sizeof(cmd), "media next"); break;
          case HostKey::Q: std::snprintf(cmd, sizeof(cmd), "media prev"); break;
          case HostKey::Y:
            simMedia.nextVariant();
            std::printf("simulated music: test track %d of %d\n", simMedia.trackIndex() + 1, SimMediaSource::trackCount());
            break;
          case HostKey::Z:
            simMedia.setConnected(!simMedia.connected());
            std::printf("simulated music: %s\n", simMedia.connected() ? "on" : "off (no phone media)");
            break;
          case HostKey::B: if (world) world->toggleRange(now); break;
          case HostKey::A: if (world) world->addTask(now); break;
          case HostKey::X: if (world) world->editTask(now); break;
          case HostKey::M:
            if (world) {
              TodoWorld::phone().loadSample(now);
              std::printf("phone: sample list\n");
            }
            break;
          case HostKey::L:
            if (world) {
              TodoWorld::phone().loadMany(60, now);
              std::printf("phone: large list (60 tasks)\n");
            }
            break;
          case HostKey::E:
            if (world) {
              TodoWorld::phone().deleteAll(now);
              std::printf("phone: all tasks deleted\n");
            }
            break;
          case HostKey::I:
            if (world && world->webAttached) {
              world->bridge->faults().cutAfter = 3;
              std::printf("bridge: the web app's next transfer will be interrupted\n");
            } else if (world) {
              world->link->cutAfter(12);
              std::printf("ble: the next transfer will be interrupted\n");
            }
            break;
          case HostKey::K:
            if (world && world->bridge) world->bridge->dropLink(now);
            break;
          case HostKey::S: std::snprintf(cmd, sizeof(cmd), "sleep"); break;
          case HostKey::W: std::snprintf(cmd, sizeof(cmd), "wake"); break;
          case HostKey::D: std::snprintf(cmd, sizeof(cmd), "demo"); break;
          case HostKey::F: std::snprintf(cmd, sizeof(cmd), "overlay togglefps"); break;
          case HostKey::F1: std::snprintf(cmd, sizeof(cmd), "overlay toggledebug"); break;
          case HostKey::R: std::snprintf(cmd, sizeof(cmd), "reset"); break;
          case HostKey::H: printKeys(); break;
          case HostKey::N:
            host->setNativeScale(!host->nativeScale());
            std::printf("native 1:1 mode %s\n", host->nativeScale() ? "on" : "off");
            break;
          case HostKey::P:
          case HostKey::F12: {
            RE_MKDIR("screenshots");
            char path[128];
            std::snprintf(path, sizeof(path), "screenshots/robot_eyes_%s_%02d.png", timestamp().c_str(),
                          screenshotCounter++);
            if (writePngRGB565(path, fb.data(), cfg::kDisplayWidth, cfg::kDisplayHeight))
              std::printf("screenshot saved: %s\n", path);
            else
              std::printf("screenshot failed: %s\n", path);
            break;
          }
          case HostKey::Escape: quit = true; break;
          default: break;
        }
      }
      if (cmd[0]) {
        std::printf("> %s\n", cmd);
        app.executeLine(cmd);
      }
    }
    if (quit) break;

    if (opt.soakSeconds > 0) soak.step(now, touch, app);
    else if (!scriptedSwipe.step(now, touch)) touch.set(ev.mouseDown, ev.mouseX, ev.mouseY);

    // Emulator-only commands (scripted demos); everything else goes to the
    // same console as on the ESP32.
    auto execute = [&](const std::string& line) {
      if (line.rfind("swipe ", 0) == 0) {
        if (scriptedSwipe.begin(line.substr(6), now)) std::printf("> %s\n", line.c_str());
        else std::printf("usage: swipe left|right|up|down\n");
      } else if (line.rfind("fault ", 0) == 0) {
        // Same faults as the I / K keys, for scripted demos.
        const std::string f = line.substr(6);
        int n = 0;
        if (world && world->webAttached && std::sscanf(f.c_str(), "cut %d", &n) == 1 && n > 0) {
          world->bridge->faults().cutAfter = n;
          std::printf("bridge: the web app's next transfer will be cut after %d frames\n", n);
        } else if (world && world->webAttached && f == "disconnect") {
          world->bridge->dropLink(now);
          std::printf("bridge: web app link dropped\n");
        } else {
          std::printf("usage: fault cut N | fault disconnect (needs the web app attached)\n");
        }
      } else if (line.rfind("shot ", 0) == 0) {
        const std::string path = line.substr(5);
        std::printf("%s: %s\n", writePngRGB565(path.c_str(), fb.data(), cfg::kDisplayWidth, cfg::kDisplayHeight) ? "screenshot saved" : "screenshot failed", path.c_str());
      } else {
        app.executeLine(line.c_str());
      }
    };
    std::string line;
    while (stdinReader.pop(line)) execute(line);
    if (!scriptedSwipe.active && commandFile.pop(line, now)) execute(line);

    if (world) world->update(now);
    simMedia.update(now);
    if (app.tick() && opt.soakSeconds > 0) soak.check(now, app);

    if (now - lastTitleMs >= 500) {
      lastTitleMs = now;
      char title[160];
      if (app.activeScreen() != ScreenId::Eyes && app.activeScreen() != ScreenId::Todo)
        std::snprintf(title, sizeof(title), "Robot Eyes Emulator - %s - %.0f FPS%s",
                      app.activeScreen() == ScreenId::Dashboard ? "dashboard"
                      : app.activeScreen() == ScreenId::Music   ? "music (simulation)"
                      : app.activeScreen() == ScreenId::Bluetooth ? "bluetooth"
                                                                  : "device",
                      app.perf().currentFps(), host->nativeScale() ? " - 1:1" : "");
      else if (app.activeScreen() == ScreenId::Todo && world)
        std::snprintf(title, sizeof(title), "Robot Eyes Emulator - to-do - %s - %d tasks - %.0f FPS%s",
                      syncIndicatorName(world->robot.indicator()), world->robot.state().count,
                      app.perf().currentFps(), host->nativeScale() ? " - 1:1" : "");
      else
        std::snprintf(title, sizeof(title), "Robot Eyes Emulator - %s - %s - %.0f FPS%s",
                      behaviorStateName(app.eyes().behavior().state()),
                      emotionName(app.eyes().engine().emotion()), app.perf().currentFps(),
                      host->nativeScale() ? " - 1:1" : "");
      host->setTitle(title);
    }

    if (opt.soakSeconds > 0) {
      // The reduced sleep frame rate is intended; only judge 1 s windows
      // that lie completely in the awake (full frame rate) phase.
      if (app.eyes().behavior().wantsLowFrameRate()) lastLowFpsMs = now;
      if (now > 5000 && now - lastLowFpsMs > 1500 && app.perf().currentFps() > 0.0f &&
          app.perf().currentFps() < worstFps)
        worstFps = app.perf().currentFps();
      if (memAfterWarmup == 0 && now > 10000) memAfterWarmup = processMemoryBytes();
      if (now - lastReportMs >= 60000) {
        lastReportMs = now;
        const SoakStats& s = soak.stats();
        std::printf("[soak %4us] fps %.1f (min %.1f) render %.2f ms | state %s | actions %u sleeps %u violations %u | mem %zu KB\n",
                    now / 1000, app.perf().currentFps(), app.perf().minFps(), app.perf().avgRenderTimeMs(),
                    behaviorStateName(app.eyes().behavior().state()), s.actions, s.sleeps, s.violations,
                    processMemoryBytes() / 1024);
        std::fflush(stdout);
      }
      if (now >= static_cast<uint32_t>(opt.soakSeconds) * 1000u) break;
    }
    hostSleep1ms();
  }

  if (opt.soakSeconds > 0) {
    const SoakStats& s = soak.stats();
    const size_t memEnd = processMemoryBytes();
    std::printf("\nSOAK RESULT after %d s\n", opt.soakSeconds);
    std::printf("  actions %u: taps %u, double taps %u, long presses %u, drags %u, swipes %u, rapid taps %u,\n"
                "  commands %u, long pauses %u, sleeps %u, wakes %u\n",
                s.actions, s.taps, s.doubleTaps, s.longPresses, s.drags, s.swipes, s.rapidTaps, s.commands,
                s.longPauses, s.sleeps, s.wakes);
    std::printf("  frames %u, average fps %.1f, worst awake 1s window fps %.1f, avg render %.2f ms, max render %.2f ms\n",
                app.perf().frames(), app.perf().averageFps(), worstFps, app.perf().avgRenderTimeMs(),
                app.perf().maxRenderTimeMs());
    std::printf("  memory (private bytes): start %zu KB, after warm-up %zu KB, end %zu KB\n", memStart / 1024,
                memAfterWarmup / 1024, memEnd / 1024);
    std::printf("  menu screens opened %u times, to-do list %u times | sync: %s\n", s.menuVisits, s.todoVisits,
                world ? syncIndicatorName(world->robot.indicator()) : "off");
    std::printf("  invariant violations: %u%s%s\n", s.violations, s.violations ? " - first: " : "",
                s.firstViolation);
    const bool memOk = memAfterWarmup == 0 || memEnd <= memAfterWarmup + 2 * 1024 * 1024;
    const bool ok = s.violations == 0 && memOk && worstFps >= 30.0f;
    std::printf("  => %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
  }
  return 0;
}
