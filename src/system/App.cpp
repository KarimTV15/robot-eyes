#include "App.h"

#include <cstdio>

#include "config.h"
#include "../common/Easing.h"
#include "../media/SpotifyCover.h"
#include "../ui/Font.h"
#include "../ui/Painter.h"

namespace re {

namespace {

const uint16_t kColText = 0xFFFF;
const uint16_t kColDim = 0x8410;

uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return packRGB565(r, g, b); }

inline uint16_t dimPixel(uint16_t c, uint32_t f) {
  const uint32_t r = ((c >> 11) & 31) * f >> 8, g = ((c >> 5) & 63) * f >> 8, b = (c & 31) * f >> 8;
  return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

// Shifts the whole frame horizontally by dx pixels and scales its brightness
// (screen transitions). In place, no extra frame buffer.
void shiftAndDim(Canvas& c, int dx, float brightness) {
  const int w = c.width(), h = c.height();
  const uint32_t f = static_cast<uint32_t>(ease::clamp01(brightness) * 256.0f);
  const uint16_t bg = packRGB565(cfg::kBackgroundR, cfg::kBackgroundG, cfg::kBackgroundB);
  if (dx >= w || dx <= -w) {
    c.fill(bg);
    return;
  }
  for (int y = 0; y < h; ++y) {
    uint16_t* row = c.data() + static_cast<size_t>(y) * static_cast<size_t>(w);
    if (dx > 0) {
      for (int x = w - 1; x >= dx; --x) row[x] = dimPixel(row[x - dx], f);
      for (int x = 0; x < dx; ++x) row[x] = bg;
    } else if (dx < 0) {
      const int s = -dx;
      for (int x = 0; x < w - s; ++x) row[x] = dimPixel(row[x + s], f);
      for (int x = w - s; x < w; ++x) row[x] = bg;
    } else if (f < 256) {
      for (int x = 0; x < w; ++x) row[x] = dimPixel(row[x], f);
    }
  }
}

void drawCentered(Canvas& c, int y, const char* text, uint16_t color) {
  int w = Canvas::textWidth(text, 1);
  c.drawText(static_cast<int>(cfg::kDisplayCenterX) - w / 2, y, text, color, 1);
}

}  // namespace

App::App(const Platform& platform, uint16_t* framebuffer, uint32_t seed)
    : p_(platform),
      canvas_(framebuffer, cfg::kDisplayWidth, cfg::kDisplayHeight),
      eyes_(seed),
      showFps_(cfg::kShowFpsDefault),
      showDebug_(cfg::kShowDebugDefault) {
  touchTransform_.rotation = cfg::kTouchRotation;
  touchTransform_.mirrorX = cfg::kTouchMirrorX;
  touchTransform_.mirrorY = cfg::kTouchMirrorY;
  touchTransform_.width = cfg::kDisplayWidth;
  touchTransform_.height = cfg::kDisplayHeight;
  eyesIndex_ = addScreen(&eyes_, ScreenId::Eyes);
  eyes_.setRenderWorker(p_.worker);
  menuCtx_.system = p_.system;
  menuCtx_.perf = &perf_;
  menuCtx_.drink = &eyes_.drink();
  dashboard_.setContext(&menuCtx_);
  music_.setContext(&menuCtx_);
  bluetooth_.setContext(&menuCtx_);
  device_.setContext(&menuCtx_);
  addScreen(&dashboard_, ScreenId::Dashboard);
  addScreen(&music_, ScreenId::Music);
  addScreen(&bluetooth_, ScreenId::Bluetooth);
  addScreen(&device_, ScreenId::Device);
  eyes_.setMenuAvailable(true);
}

int App::addScreen(BaseScreen* s, ScreenId id) {
  const int idx = screens_.add(s);
  if (idx >= 0) ids_[idx] = id;
  return idx;
}

void App::attachTodo(RobotLink* link) {
  link_ = link;
  menuCtx_.link = link;
  todo_.setLink(link);
  if (link && todoIndex_ < 0) todoIndex_ = addScreen(&todo_, ScreenId::Todo);
}

void App::attachMedia(IMediaSource* media) { menuCtx_.media = media; }

int App::indexOf(ScreenId id) const {
  if (id == ScreenId::None) return -1;
  if (id == ScreenId::Todo && !link_) return -1;
  for (int i = 0; i < screens_.count(); ++i)
    if (ids_[i] == id) return i;
  return -1;
}

ScreenId App::activeScreen() const {
  const int target = transition_ == Transition::Out ? transitionTo_ : screens_.activeIndex();
  return target >= 0 ? ids_[target] : ScreenId::None;
}

bool App::showScreen(ScreenId id, int dir) {
  const int idx = indexOf(id);
  if (idx < 0 || transition_ != Transition::None) return false;
  if (idx == screens_.activeIndex()) return true;
  transitionFrom_ = screens_.activeIndex();
  transitionTo_ = idx;
  // Deeper: the old screen leaves to the left; back up: to the right.
  if (dir != 0) transitionDir_ = dir < 0 ? -1 : 1;
  else transitionDir_ = screenDepth(id) > screenDepth(activeScreen()) ? -1 : 1;
  transition_ = Transition::Out;
  transitionStartMs_ = p_.clock->millis();
  return true;
}

void App::runTransition(uint32_t now, uint64_t nowUs) {
  static_cast<void>(nowUs);
  const float dist = static_cast<float>(cfg::kScreenSlideDistPx);
  if (transition_ == Transition::Out) {
    float k = static_cast<float>(now - transitionStartMs_) / static_cast<float>(cfg::kScreenSlideOutMs);
    if (k >= 1.0f) {
      screens_.setActive(transitionTo_, now);
      screens_.active()->suppressInputUntilRelease();
      transition_ = Transition::In;
      transitionStartMs_ = now;
    } else {
      BaseScreen* s = screens_.active();
      s->update(now);
      s->render(canvas_, true);
      const float e = ease::easeInCubic(k);
      shiftAndDim(canvas_, static_cast<int>(transitionDir_ * dist * e), 1.0f - e);
      return;
    }
  }
  float k = static_cast<float>(now - transitionStartMs_) / static_cast<float>(cfg::kScreenSlideInMs);
  if (k > 1.0f) k = 1.0f;
  BaseScreen* s = screens_.active();
  s->update(now);
  s->render(canvas_, true);
  const float e = ease::easeOutCubic(k);
  shiftAndDim(canvas_, static_cast<int>(-transitionDir_ * dist * (1.0f - e)), e);
  if (k >= 1.0f) {
    transition_ = Transition::None;
    forceNext_ = true;
  }
}

void App::begin(bool withBoot) {
  const uint32_t now = p_.clock->millis();
  perf_.reset(p_.clock->micros());
  screens_.setActive(0, now);
  eyes_.restart(now, withBoot);
  const uint32_t drinkMin =
      p_.settings ? p_.settings->getU32("drinkMin", cfg::kDrinkDefaultIntervalMin) : cfg::kDrinkDefaultIntervalMin;
  eyes_.drink().begin(now, drinkMin);
  savedDrinkVersion_ = eyes_.drink().settingsVersion();
  canvas_.fill(packRGB565(cfg::kBackgroundR, cfg::kBackgroundG, cfg::kBackgroundB));
  firstFrame_ = true;
  nextFrameUs_ = 0;
  lastTouchPollMs_ = now;
  applyBacklight();
}

void App::applyBacklight() {
  if (!p_.backlight) return;
  BaseScreen* s = screens_.active();
  float level = s ? s->backlightLevel() : cfg::kBacklightAwake;
  float diff = level - lastBacklight_;
  if (diff < 0) diff = -diff;
  if (lastBacklight_ < 0.0f || diff > 0.002f) {
    p_.backlight->setLevel(level);
    lastBacklight_ = level;
  }
}

bool App::tick() {
  BaseScreen* screen = screens_.active();
  if (!screen) return false;
  const uint32_t now = p_.clock->millis();
  if (link_) {
    // Track changes -> nowPlaying event (the phone app sends the cover).
    if (menuCtx_.media && menuCtx_.media->version() != lastMediaVersion_) {
      lastMediaVersion_ = menuCtx_.media->version();
      MediaState ms;
      menuCtx_.media->snapshot(ms);
      link_->setNowPlaying(ms, now);
    }
    link_->update(now);
  }

  if (firstFrame_ || now - lastTouchPollMs_ >= cfg::kTouchPollIntervalMs) {
    lastTouchPollMs_ = now;
    TouchSample s = p_.touch ? touchTransform_.apply(p_.touch->read()) : TouchSample{};
    lastTouch_ = s;
    if (transition_ == Transition::None) screen->handleTouch(s, now);
  }
  if (transition_ == Transition::None) {
    const ScreenId nav = screen->takeNavigation();
    if (nav != ScreenId::None) showScreen(nav, screen->navigationDirection());
  }

  const uint64_t nowUs = p_.clock->micros();
  if (!firstFrame_ && nowUs < nextFrameUs_) return false;
  const bool lowRate = screen->wantsLowFrameRate() && transition_ == Transition::None;
  const uint64_t interval = 1000000ULL / (lowRate ? cfg::kSleepFps : cfg::kTargetFps);
  if (firstFrame_ || nowUs - nextFrameUs_ > interval) nextFrameUs_ = nowUs + interval;
  else nextFrameUs_ += interval;

  perf_.frameStart(nowUs);
  const bool overlayOn = showFps_ || showDebug_;
  const bool pairing = link_ && link_->pairingActive();
  Rect dirty;
  if (transition_ != Transition::None) {
    runTransition(now, nowUs);
    applyBacklight();
    dirty = canvas_.bounds();
  } else {
    screen->update(now);
    applyBacklight();
    const bool force = firstFrame_ || overlayOn || overlayWasOn_ || forceNext_ || pairing || pairingShown_;
    forceNext_ = false;
    dirty = screen->render(canvas_, force);
  }
  if (pairing) {
    drawPairing();
    dirty = canvas_.bounds();
  }
  pairingShown_ = pairing;
  if (overlayOn) {
    drawOverlay();
    dirty = canvas_.bounds();
  }
  overlayWasOn_ = overlayOn;
  perf_.renderDone(p_.clock->micros());
  saveSettings();

  const bool presented = !dirty.empty();
  if (presented && p_.display) p_.display->present(canvas_, dirty);
  perf_.frameEnd(p_.clock->micros(), presented);
  firstFrame_ = false;
  return true;
}

void App::saveSettings() {
  // Only when the interval changed (robot button or console): one NVS write.
  if (eyes_.drink().settingsVersion() == savedDrinkVersion_) return;
  savedDrinkVersion_ = eyes_.drink().settingsVersion();
  if (p_.settings) p_.settings->setU32("drinkMin", eyes_.drink().intervalMin());
}

void App::runDrinkCommand(const Command& cmd, uint32_t now) {
  DrinkReminder& d = eyes_.drink();
  char buf[160];
  if (cmd.index == 1) {  // drink now
    if (activeScreen() != ScreenId::Eyes) showScreen(ScreenId::Eyes);
    if (!eyes_.drinkNow(now)) {
      p_.out->write(d.showing() ? "ERR the glass is already showing\n"
                                : "ERR robot is asleep - double tap (or 'wake') first\n");
      return;
    }
    p_.out->write("OK drink reminder shown - tap the eyes to drink\n");
    return;
  }
  if (cmd.index == 2) {
    d.setInterval(cmd.minutes, now);
    saveSettings();
    if (cmd.minutes == 0) std::snprintf(buf, sizeof(buf), "OK drink reminder off\n");
    else std::snprintf(buf, sizeof(buf), "OK drink reminder every %lu min (next in %lu min)\n",
                       static_cast<unsigned long>(cmd.minutes), static_cast<unsigned long>(cmd.minutes));
    p_.out->write(buf);
    return;
  }
  if (d.intervalMin() == 0) {
    std::snprintf(buf, sizeof(buf), "drink: off | phase %s | shown %lu drunk %lu missed %lu\n",
                  drinkPhaseName(d.phase()), static_cast<unsigned long>(d.shownCount()),
                  static_cast<unsigned long>(d.drunkCount()), static_cast<unsigned long>(d.missedCount()));
  } else {
    const uint32_t ms = d.msUntilDue(now);
    std::snprintf(buf, sizeof(buf),
                  "drink: every %lu min | phase %s | next in %lu:%02lu min%s | shown %lu drunk %lu missed %lu\n",
                  static_cast<unsigned long>(d.intervalMin()), drinkPhaseName(d.phase()),
                  static_cast<unsigned long>(ms / 60000u), static_cast<unsigned long>((ms / 1000u) % 60u),
                  ms == 0 && !d.showing() ? " (waits for the eyes)" : "",
                  static_cast<unsigned long>(d.shownCount()), static_cast<unsigned long>(d.drunkCount()),
                  static_cast<unsigned long>(d.missedCount()));
  }
  p_.out->write(buf);
}

void App::drawOverlay() {
  char line[64];
  if (showDebug_) {
    ScreenDebugInfo info;
    screens_.active()->describe(info);
    if (info.hasFrame) {
      for (int i = 0; i < 2; ++i) {
        const EyeFrame& e = info.frame.eyes[i];
        canvas_.drawRectOutline(e.bounds, rgb(170, 40, 40));
        canvas_.drawCross(static_cast<int>(e.cx), static_cast<int>(e.cy), 5, rgb(255, 220, 0));
      }
      if (info.frame.zzz > 0.01f) canvas_.drawRectOutline(info.frame.zzzBounds, rgb(90, 90, 160));
    }
    const int cx = static_cast<int>(cfg::kDisplayCenterX), cy = static_cast<int>(cfg::kDisplayCenterY);
    const int gx = cx + static_cast<int>(info.gaze.x * 60.0f);
    const int gy = cy + static_cast<int>(info.gaze.y * 60.0f);
    const int tx = cx + static_cast<int>(info.gazeTarget.x * 60.0f);
    const int ty = cy + static_cast<int>(info.gazeTarget.y * 60.0f);
    canvas_.drawLine(cx, cy, gx, gy, rgb(0, 220, 90));
    canvas_.drawCross(tx, ty, 3, rgb(0, 200, 255));
    if (info.touchDown) {
      canvas_.drawCross(info.touchX, info.touchY, 8, rgb(255, 0, 255));
      canvas_.drawRectOutline(Rect{info.touchX - 4, info.touchY - 4, info.touchX + 5, info.touchY + 5},
                              rgb(255, 0, 255));
    }
    std::snprintf(line, sizeof(line), "STATE %s", info.state);
    drawCentered(canvas_, 30, line, kColText);
    std::snprintf(line, sizeof(line), "EMO %s", info.emotion);
    drawCentered(canvas_, 41, line, kColText);
    std::snprintf(line, sizeof(line), "ANIM %s", info.animation);
    drawCentered(canvas_, 52, line, kColDim);
    std::snprintf(line, sizeof(line), "GAZE %+.2f %+.2f", info.gaze.x, info.gaze.y);
    drawCentered(canvas_, 63, line, kColDim);
    std::snprintf(line, sizeof(line), "FPS %.1f  FT %.1fMS", perf_.currentFps(), perf_.frameTimeMs());
    drawCentered(canvas_, 296, line, kColText);
    std::snprintf(line, sizeof(line), "RENDER %.2fMS  BL %d%%", perf_.renderTimeMs(),
                  static_cast<int>(screens_.active()->backlightLevel() * 100.0f + 0.5f));
    drawCentered(canvas_, 307, line, kColDim);
    if (info.touchDown) std::snprintf(line, sizeof(line), "TOUCH %d,%d DOWN", info.touchX, info.touchY);
    else std::snprintf(line, sizeof(line), "TOUCH UP");
    drawCentered(canvas_, 318, line, kColDim);
  } else if (showFps_) {
    std::snprintf(line, sizeof(line), "%.0f FPS", perf_.currentFps());
    drawCentered(canvas_, 26, line, kColText);
  }
}

void App::feedConsoleChar(char c) {
  if (console_.feed(c)) executeLine(console_.line());
}

void App::printFps() {
  char buf[200];
  std::snprintf(buf, sizeof(buf),
                "fps: current %.1f | average %.1f | min %.1f\n"
                "frame %.2f ms | render %.2f ms (avg %.2f, max %.2f) | present %.2f ms\n",
                perf_.currentFps(), perf_.averageFps(), perf_.minFps(), perf_.frameTimeMs(),
                perf_.renderTimeMs(), perf_.avgRenderTimeMs(), perf_.maxRenderTimeMs(),
                perf_.presentTimeMs());
  p_.out->write(buf);
}

void App::printStatus() {
  char buf[200];
  ScreenDebugInfo info;
  screens_.active()->describe(info);
  const EyesEngine& eng = eyes_.engine();
  std::snprintf(buf, sizeof(buf), "state: %s | emotion: %s%s | animation: %s\n", info.state,
                info.emotion, eng.emotions().isTransitioning() ? " (transitioning)" : "",
                info.animation);
  p_.out->write(buf);
  const BehaviorController& bc = eyes_.behavior();
  std::snprintf(buf, sizeof(buf), "sleep: %s (only a double tap changes this)\n",
                sleepPhaseName(bc.sleepPhase()));
  p_.out->write(buf);
  std::snprintf(buf, sizeof(buf), "gaze: %+.2f %+.2f (target %+.2f %+.2f)\n", info.gaze.x,
                info.gaze.y, info.gazeTarget.x, info.gazeTarget.y);
  p_.out->write(buf);
  if (info.touchDown) std::snprintf(buf, sizeof(buf), "touch: DOWN at %d,%d\n", info.touchX, info.touchY);
  else std::snprintf(buf, sizeof(buf), "touch: up\n");
  p_.out->write(buf);
  if (p_.system) {
    MemoryInfo m = p_.system->memory();
    if (m.available) {
      std::snprintf(buf, sizeof(buf),
                    "memory: PSRAM %lu/%lu bytes free | heap free %lu (min %lu) | framebuffer in %s\n",
                    static_cast<unsigned long>(m.psramFree), static_cast<unsigned long>(m.psramTotal),
                    static_cast<unsigned long>(m.heapFree), static_cast<unsigned long>(m.heapMinFree),
                    m.framebufferInPsram ? "PSRAM" : "internal RAM");
    } else {
      std::snprintf(buf, sizeof(buf), "memory: n/a on %s\n", p_.system->platformName());
    }
    p_.out->write(buf);
  }
  std::snprintf(buf, sizeof(buf), "backlight: %d%% | fps: %.1f (avg %.1f)\n",
                static_cast<int>(screens_.active()->backlightLevel() * 100.0f + 0.5f),
                perf_.currentFps(), perf_.averageFps());
  p_.out->write(buf);
}

void App::executeLine(const char* line) {
  if (!line) return;
  char err[128];
  Command cmd;
  if (line[0] == '_' && line[1] == '_') {
    p_.out->write("ERR line too long\n");
    return;
  }
  // Wi-Fi and Spotify settings keep the case of their values and may be
  // long (setup page): handled by the platform's network service.
  if (isNetCommandLine(line)) {
    if (p_.net) p_.net->command(line, *p_.out);
    else p_.out->write("ERR wifi/spotify: only on the robot (ESP32), not in the emulator\n");
    return;
  }
  if (!parseCommand(line, cmd, err, sizeof(err))) {
    if (err[0]) {
      p_.out->write("ERR ");
      p_.out->write(err);
      p_.out->write("\n");
    }
    return;
  }
  const uint32_t now = p_.clock->millis();
  switch (cmd.type) {
    case CommandType::Help:
      p_.out->write(commandHelpText());
      return;
    case CommandType::Fps:
      printFps();
      return;
    case CommandType::Status:
      printStatus();
      return;
    case CommandType::Overlay:
      switch (cmd.overlay) {
        case OverlayMode::Off: showFps_ = false; showDebug_ = false; break;
        case OverlayMode::Fps: showFps_ = true; showDebug_ = false; break;
        case OverlayMode::Debug: showDebug_ = true; break;
        case OverlayMode::ToggleFps: showFps_ = !showFps_; break;
        case OverlayMode::ToggleDebug: showDebug_ = !showDebug_; break;
      }
      p_.out->write(showDebug_ ? "OK overlay debug\n" : (showFps_ ? "OK overlay fps\n" : "OK overlay off\n"));
      return;
    case CommandType::ShowTodo:
    case CommandType::ShowEyes:
    case CommandType::ShowDashboard:
    case CommandType::ShowMusic:
    case CommandType::ShowBluetooth:
    case CommandType::ShowDevice: {
      ScreenId id = ScreenId::Eyes;
      switch (cmd.type) {
        case CommandType::ShowTodo: id = ScreenId::Todo; break;
        case CommandType::ShowDashboard: id = ScreenId::Dashboard; break;
        case CommandType::ShowMusic: id = ScreenId::Music; break;
        case CommandType::ShowBluetooth: id = ScreenId::Bluetooth; break;
        case CommandType::ShowDevice: id = ScreenId::Device; break;
        default: break;
      }
      const int idx = indexOf(id);
      if (idx < 0) {
        p_.out->write("ERR to-do list not available (no sync engine)\n");
        return;
      }
      if (!showScreen(id)) {
        p_.out->write("ERR screen change in progress\n");
        return;
      }
      char buf[40];
      std::snprintf(buf, sizeof(buf), "OK %s\n", screens_.at(idx)->name());
      p_.out->write(buf);
      return;
    }
    case CommandType::Media:
      runMediaCommand(cmd);
      return;
    case CommandType::Tasks:
      printTasks();
      return;
    case CommandType::Drink:
      runDrinkCommand(cmd, now);
      return;
    case CommandType::Ble:
      if (cmd.index == 1) {  // ble forget
        if (!p_.forgetBonds) p_.out->write("ERR no stored Bluetooth pairings on this platform\n");
        else if (p_.forgetBonds()) p_.out->write("OK all pairings deleted - pair the iPhone again (and remove 'Robot Eyes' there)\n");
        else p_.out->write("ERR deleting the pairings failed\n");
        return;
      }
      printBle();
      return;
    case CommandType::Toggle: {
      if (!link_) {
        p_.out->write("ERR to-do list not available\n");
        return;
      }
      todo_.refresh();
      if (!todo_.toggleDisplayed(cmd.index - 1, now)) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "ERR no task %d (there are %d)\n", cmd.index, todo_.displayedTaskCount());
        p_.out->write(buf);
        return;
      }
      p_.out->write("OK toggled\n");
      return;
    }
    default:
      break;
  }
  if (screens_.active()->handleCommand(cmd, now, *p_.out)) return;
  // Eyes commands while the to-do list is shown: run them and go back to the eyes.
  if (screens_.active() != &eyes_ && eyes_.handleCommand(cmd, now, *p_.out)) {
    showScreen(ScreenId::Eyes);
    return;
  }
  p_.out->write("ERR command not supported here\n");
}

void App::drawPairing() {
  const uint16_t bg = packRGB565(cfg::kBackgroundR, cfg::kBackgroundG, cfg::kBackgroundB);
  canvas_.fill(bg);
  Painter p(canvas_);
  const Color eye = colorFrom8(cfg::kEyeColorR, cfg::kEyeColorG, cfg::kEyeColorB);
  const Color text = colorFrom8(cfg::kTodoTextR, cfg::kTodoTextG, cfg::kTodoTextB);
  const Color dim = colorFrom8(cfg::kTodoDimR, cfg::kTodoDimG, cfg::kTodoDimB);
  auto center = [this](const Font& f, int baseline, const char* s, Color c, int tracking) {
    const int w = f.measure(s, tracking);
    f.draw(canvas_, static_cast<int>(cfg::kDisplayCenterX) - w / 2, baseline, s, c, 255, canvas_.bounds(), tracking);
  };
  p.strokeCircle(cfg::kDisplayCenterX, cfg::kDisplayCenterY, cfg::kSafeRadius - 6.0f, 2.0f, eye, 90);
  center(fontHeading(), 112, "KOPPELN", eye, 3);
  center(fontSmall(), 140, "Diesen Code am iPhone eingeben", dim, 0);
  char code[12];
  const uint32_t pk = link_ ? link_->passkey() % 1000000u : 0;
  std::snprintf(code, sizeof(code), "%03u %03u", static_cast<unsigned>(pk / 1000), static_cast<unsigned>(pk % 1000));
  center(fontDigits(), 214, code, text, 4);
  center(fontSmall(), 262, "Bluetooth-Kopplungsanfrage", dim, 0);
}

void App::benchScreens() {
  const uint32_t now = p_.clock->millis();
  char buf[96];
  for (int i = 0; i < screens_.count(); ++i) {
    BaseScreen* s = screens_.at(i);
    if (i != screens_.activeIndex() && i != eyesIndex_) s->onEnter(now);
    s->update(now);
    uint64_t best = ~0ull;
    for (int k = 0; k < 5; ++k) {
      const uint64_t t0 = p_.clock->micros();
      s->render(canvas_, true);
      const uint64_t dt = p_.clock->micros() - t0;
      if (dt < best) best = dt;
    }
    std::snprintf(buf, sizeof(buf), "[bench] full render %-10s %6.2f ms\n", s->name(), static_cast<double>(best) / 1000.0);
    p_.out->write(buf);
  }
  const uint64_t t0 = p_.clock->micros();
  canvas_.fill(packRGB565(cfg::kBackgroundR, cfg::kBackgroundG, cfg::kBackgroundB));
  std::snprintf(buf, sizeof(buf), "[bench] canvas fill %.2f ms\n", static_cast<double>(p_.clock->micros() - t0) / 1000.0);
  p_.out->write(buf);
  const uint64_t t1 = p_.clock->micros();
  shiftAndDim(canvas_, 30, 0.5f);
  std::snprintf(buf, sizeof(buf), "[bench] shiftAndDim %.2f ms\n", static_cast<double>(p_.clock->micros() - t1) / 1000.0);
  p_.out->write(buf);
  forceNext_ = true;
}

void App::runMediaCommand(const Command& cmd) {
  IMediaSource* m = menuCtx_.media;
  if (!m) {
    p_.out->write("ERR no media source\n");
    return;
  }
  if (cmd.media != MediaAction::Status) {
    MediaCommand c = MediaCommand::TogglePlayPause;
    switch (cmd.media) {
      case MediaAction::Play: c = MediaCommand::Play; break;
      case MediaAction::Pause: c = MediaCommand::Pause; break;
      case MediaAction::Next: c = MediaCommand::NextTrack; break;
      case MediaAction::Prev: c = MediaCommand::PreviousTrack; break;
      default: break;
    }
    p_.out->write(m->send(c) ? "OK media command sent\n" : "ERR media command not sent (no phone media service)\n");
    return;
  }
  MediaState s;
  m->snapshot(s);
  char buf[400];
  const uint32_t now = p_.clock->millis();
  std::snprintf(buf, sizeof(buf),
                "media: source=%s playback=%s rate=%.2f elapsed=%.1f duration=%.1f commands=0x%lx\n"
                "  player='%s'\n  title='%s'\n  artist='%s'\n  album='%s'\n",
                mediaSourceStatusName(s.status), playbackStateName(s.playback), static_cast<double>(s.rate),
                static_cast<double>(s.elapsedAt(now)), static_cast<double>(s.durationSec),
                static_cast<unsigned long>(s.supportedCommands), s.player, s.title, s.artist, s.album);
  p_.out->write(buf);
  if (link_ && link_->artwork()) {
    const ArtworkStore& a = *link_->artwork();
    char key[9];
    artworkKeyText(a.currentKey(), key);
    std::snprintf(buf, sizeof(buf), "  cover: %s (key %s) | app sends covers: %s | received %lu rejected %lu\n",
                  artViewName(a.view(now)), a.currentKey() ? key : "-", link_->peerSendsArtwork() ? "yes" : "no",
                  static_cast<unsigned long>(a.received()), static_cast<unsigned long>(a.rejected()));
    p_.out->write(buf);
  }
}

void App::printTasks() {
  if (!link_) {
    p_.out->write("ERR to-do list not available\n");
    return;
  }
  todo_.refresh();
  const TodoState& s = link_->state();
  char buf[200];
  std::snprintf(buf, sizeof(buf), "tasks: %d (%d active) | revision %lu | %s\n", s.count, s.activeCount(),
                static_cast<unsigned long>(s.revision), s.hasSnapshot ? "synchronized list" : "never synchronized");
  p_.out->write(buf);
  for (int i = 0; i < todo_.displayedTaskCount(); ++i) {
    const int k = todo_.displayedTask(i);
    if (k < 0) break;
    const TodoTask& t = s.tasks[k];
    std::snprintf(buf, sizeof(buf), "%3d. [%c] %s%s\n", i + 1, t.completed ? 'x' : ' ', t.title,
                  t.priority == TaskPriority::High ? "  (!)" : (t.priority == TaskPriority::Low ? "  (low)" : ""));
    p_.out->write(buf);
  }
  if (s.pendingCount > 0) {
    std::snprintf(buf, sizeof(buf), "%d change(s) waiting for the iPhone\n", s.pendingCount);
    p_.out->write(buf);
  }
}

void App::printBle() {
  if (!link_) {
    p_.out->write("ble: not available\n");
    return;
  }
  static const char* const kStates[] = {"idle (advertising)", "connected", "ready", "receiving", "saving"};
  const RobotLinkStats& st = link_->stats();
  char buf[220];
  std::snprintf(buf, sizeof(buf), "ble: %s | sync: %s | ATT MTU %u | time %s\n",
                kStates[static_cast<int>(link_->linkState())], syncIndicatorName(link_->indicator()),
                static_cast<unsigned>(link_->attMtu()), link_->hasTime() ? "set" : "unknown");
  p_.out->write(buf);
  {
    const ConnectionPresence& pr = link_->presence();
    const uint32_t now = p_.clock->millis();
    std::snprintf(buf, sizeof(buf), "phone: %s (\"%s\") | paired phone known: %s | connects %lu losses %lu | advertising %s\n",
                  presenceName(pr.phase()), presenceLabel(pr.phase()), pr.knownPhone() ? "yes" : "no",
                  static_cast<unsigned long>(pr.connects()), static_cast<unsigned long>(pr.losses()),
                  link_->connected() ? "off (connected)" : pr.wantsFastAdvertising(now) ? "fast" : "slow");
    p_.out->write(buf);
  }
  std::snprintf(buf, sizeof(buf), "store %s | revision %lu | pending %d%s\n", link_->state().storeId,
                static_cast<unsigned long>(link_->state().revision), link_->state().pendingCount,
                link_->storageError() ? " | STORAGE ERROR" : "");
  p_.out->write(buf);
  std::snprintf(buf, sizeof(buf),
                "frames in %lu out %lu | messages %lu | snapshots %lu deltas %lu | duplicates %lu | nacks %lu%s%s | "
                "saves %lu (failed %lu)\n",
                static_cast<unsigned long>(st.framesIn), static_cast<unsigned long>(st.framesOut),
                static_cast<unsigned long>(st.messagesIn), static_cast<unsigned long>(st.snapshots),
                static_cast<unsigned long>(st.deltas), static_cast<unsigned long>(st.duplicates),
                static_cast<unsigned long>(st.nacks), st.nacks ? " last " : "", st.nacks ? st.lastNack : "",
                static_cast<unsigned long>(st.saves), static_cast<unsigned long>(st.saveFailures));
  p_.out->write(buf);
}

}  // namespace re
