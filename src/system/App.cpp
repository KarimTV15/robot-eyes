#include "App.h"

#include <cstdio>

#include "config.h"

namespace re {

namespace {

const uint16_t kColText = 0xFFFF;
const uint16_t kColDim = 0x8410;

uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return packRGB565(r, g, b); }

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
  screens_.add(&eyes_);
}

void App::begin(bool withBoot) {
  const uint32_t now = p_.clock->millis();
  perf_.reset(p_.clock->micros());
  screens_.setActive(0, now);
  eyes_.restart(now, withBoot);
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

  if (firstFrame_ || now - lastTouchPollMs_ >= cfg::kTouchPollIntervalMs) {
    lastTouchPollMs_ = now;
    TouchSample s = p_.touch ? touchTransform_.apply(p_.touch->read()) : TouchSample{};
    lastTouch_ = s;
    screen->handleTouch(s, now);
  }

  const uint64_t nowUs = p_.clock->micros();
  if (!firstFrame_ && nowUs < nextFrameUs_) return false;
  const uint64_t interval = 1000000ULL / (screen->wantsLowFrameRate() ? cfg::kSleepFps : cfg::kTargetFps);
  if (firstFrame_ || nowUs - nextFrameUs_ > interval) nextFrameUs_ = nowUs + interval;
  else nextFrameUs_ += interval;

  perf_.frameStart(nowUs);
  screen->update(now);
  applyBacklight();

  const bool overlayOn = showFps_ || showDebug_;
  const bool force = firstFrame_ || overlayOn || overlayWasOn_;
  Rect dirty = screen->render(canvas_, force);
  if (overlayOn) {
    drawOverlay();
    dirty = canvas_.bounds();
  }
  overlayWasOn_ = overlayOn;
  perf_.renderDone(p_.clock->micros());

  const bool presented = !dirty.empty();
  if (presented && p_.display) p_.display->present(canvas_, dirty);
  perf_.frameEnd(p_.clock->micros(), presented);
  firstFrame_ = false;
  return true;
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
    default:
      break;
  }
  if (!screens_.active()->handleCommand(cmd, now, *p_.out)) p_.out->write("ERR command not supported here\n");
}

}  // namespace re
