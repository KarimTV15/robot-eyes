// RGB565 canvas over an externally owned framebuffer.
// The desktop emulator and the ESP32 firmware render into the same format,
// so the pixels shown in the emulator are the pixels sent to the panel.
#pragma once

#include <cstdint>

#include "Types.h"

namespace re {

class Canvas {
 public:
  Canvas() = default;
  Canvas(uint16_t* pixels, int width, int height) : px_(pixels), w_(width), h_(height) {}

  uint16_t* data() { return px_; }
  const uint16_t* data() const { return px_; }
  int width() const { return w_; }
  int height() const { return h_; }
  Rect bounds() const { return Rect{0, 0, w_, h_}; }
  bool valid() const { return px_ != nullptr && w_ > 0 && h_ > 0; }

  uint16_t get(int x, int y) const {
    if (x < 0 || y < 0 || x >= w_ || y >= h_) return 0;
    return px_[y * w_ + x];
  }
  void set(int x, int y, uint16_t c) {
    if (x < 0 || y < 0 || x >= w_ || y >= h_) return;
    px_[y * w_ + x] = c;
  }

  void fill(uint16_t c);
  void fillRect(const Rect& r, uint16_t c);

  // Per-channel max blend of an 8-bit RGB color (used for additive-looking
  // glow on a black background without ordering artifacts).
  void maxBlend(int x, int y, uint8_t r, uint8_t g, uint8_t b);

  // Debug drawing helpers (no anti-aliasing).
  void drawHLine(int x0, int x1, int y, uint16_t c);
  void drawVLine(int x, int y0, int y1, uint16_t c);
  void drawRectOutline(const Rect& r, uint16_t c);
  void drawLine(int x0, int y0, int x1, int y1, uint16_t c);
  void drawCross(int x, int y, int size, uint16_t c);

  // 5x7 bitmap text, uppercase. Returns the x after the last glyph.
  int drawText(int x, int y, const char* text, uint16_t c, int scale = 1);
  static int textWidth(const char* text, int scale = 1);

 private:
  uint16_t* px_ = nullptr;
  int w_ = 0;
  int h_ = 0;
};

}  // namespace re
