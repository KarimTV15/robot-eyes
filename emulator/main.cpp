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
#include "hardware/desktop/DesktopPlatform.h"
#include "hardware/desktop/SoakDriver.h"
#include "system/App.h"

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
      "  --help\n");
}

void printKeys() {
  std::printf(
      "Mouse: click = tap, double click = double tap, hold = long press,\n"
      "       hold + move = eyes follow, fast drag = swipe, many clicks = angry\n"
      "Keys:  1 neutral 2 happy 3 sad 4 angry 5 tired 6 surprised 7 love 8 suspicious 9 wink\n"
      "       Space blink | arrows look | S sleep | W wake | D demo | F fps | F1 debug\n"
      "       R reset | N native 1:1 | P/F12 screenshot | H help | Esc quit\n"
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
    } else if (a == "--screenshots") {
      const char* v = next("--screenshots");
      if (!v) return false;
      o.screenshotDir = v;
    } else if (a == "--help" || a == "-h") {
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

  App app(p, fb.data(), opt.seed);
  app.setShowDebug(opt.debug);
  app.setShowFps(opt.fps);
  app.begin(opt.boot);

  std::printf("Robot Eyes Emulator %s (%s backend, seed %u)\n", ROBOT_EYES_VERSION, host->backendName(), opt.seed);
  printKeys();

  StdinReader stdinReader;
  if (opt.soakSeconds == 0) stdinReader.start();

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
          case HostKey::Left: std::snprintf(cmd, sizeof(cmd), "look -1 0"); break;
          case HostKey::Right: std::snprintf(cmd, sizeof(cmd), "look 1 0"); break;
          case HostKey::Up: std::snprintf(cmd, sizeof(cmd), "look 0 -1"); break;
          case HostKey::Down: std::snprintf(cmd, sizeof(cmd), "look 0 1"); break;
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
    else touch.set(ev.mouseDown, ev.mouseX, ev.mouseY);

    std::string line;
    while (stdinReader.pop(line)) app.executeLine(line.c_str());

    if (app.tick() && opt.soakSeconds > 0) soak.check(now, app);

    if (now - lastTitleMs >= 500) {
      lastTitleMs = now;
      char title[160];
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
    std::printf("  invariant violations: %u%s%s\n", s.violations, s.violations ? " - first: " : "",
                s.firstViolation);
    const bool memOk = memAfterWarmup == 0 || memEnd <= memAfterWarmup + 2 * 1024 * 1024;
    const bool ok = s.violations == 0 && memOk && worstFps >= 30.0f;
    std::printf("  => %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
  }
  return 0;
}
