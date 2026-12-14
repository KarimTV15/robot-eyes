// Desktop implementations of the platform interfaces used by the emulator
// and by the tests. They contain no application logic.
#pragma once

#include <cstdint>
#include <vector>

#include "../../common/IBacklight.h"
#include "../../common/IClock.h"
#include "../../common/IDisplay.h"
#include "../../common/IOutput.h"
#include "../../common/ITouch.h"
#include "IHostWindow.h"

namespace re {

class DesktopBacklight : public IBacklight {
 public:
  void setLevel(float level) override;
  float level() const override { return level_; }
  uint32_t changeCount() const { return changes_; }

 private:
  float level_ = 0.0f;
  uint32_t changes_ = 0;
};

// Converts RGB565 frames to XRGB for the host window. Pixels outside the
// round screen are drawn as a dark bezel and the backlight level dims the
// image, so the emulator shows what the round panel would show.
class DesktopDisplay : public IDisplay {
 public:
  DesktopDisplay(int width, int height, IHostWindow* host, const DesktopBacklight* backlight);
  int width() const override { return w_; }
  int height() const override { return h_; }
  void present(const Canvas& canvas, const Rect& region) override;

  uint32_t presentCount() const { return presents_; }
  const Rect& lastRegion() const { return lastRegion_; }
  void setShowBezel(bool on) { bezel_ = on; }

 private:
  int w_, h_;
  IHostWindow* host_;
  const DesktopBacklight* backlight_;
  std::vector<uint32_t> xrgb_;
  std::vector<uint8_t> mask_;  // 0 outside, 1 inside, 2 rim
  bool bezel_ = true;
  uint32_t presents_ = 0;
  Rect lastRegion_;
};

// Touch fed by the mouse (or a synthetic input driver).
class DesktopTouch : public ITouch {
 public:
  TouchSample read() override { return sample_; }
  void set(bool pressed, int x, int y);
  const TouchSample& current() const { return sample_; }

 private:
  TouchSample sample_;
};

class DesktopClock : public IClock {
 public:
  DesktopClock();
  uint32_t millis() const override;
  uint64_t micros() const override;

 private:
  uint64_t startUs_;
};

// Manually advanced clock for deterministic tests and the fast soak test.
class ManualClock : public IClock {
 public:
  uint32_t millis() const override { return static_cast<uint32_t>(us_ / 1000ULL); }
  uint64_t micros() const override { return us_; }
  void advanceMs(uint32_t ms) { us_ += static_cast<uint64_t>(ms) * 1000ULL; }
  void advanceUs(uint64_t us) { us_ += us; }
  void setMs(uint64_t ms) { us_ = ms * 1000ULL; }

 private:
  uint64_t us_ = 1000000ULL;  // start at 1 s so "0" never means "unset"
};

class StdOutput : public IOutput {
 public:
  void write(const char* text) override;
};

class DesktopSystemInfo : public ISystemInfo {
 public:
  MemoryInfo memory() const override { return MemoryInfo{}; }
  const char* platformName() const override { return "desktop emulator"; }
};

// Writes an RGB565 buffer as an 8-bit RGB PNG (uncompressed deflate blocks).
bool writePngRGB565(const char* path, const uint16_t* pixels, int width, int height);
// Reads PNGs written by writePngRGB565 (8-bit RGB, stored blocks only).
bool readPngRGB(const char* path, std::vector<uint8_t>& rgb, int& width, int& height);

}  // namespace re
