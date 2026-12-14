#include "WaveshareDisplay.h"

#include <esp_heap_caps.h>

#include "Esp32Board.h"
#include "hardware_config.h"

namespace re {

bool WaveshareDisplay::begin() {
  board_.resetLcd();
  // QSPI data lines: D0 = MOSI, D1 = MISO, D2 = WP, D3 = HD.
  bus_ = new Arduino_ESP32QSPI(hw::kLcdCs, hw::kLcdSck, hw::kLcdD0, hw::kLcdD1, hw::kLcdD2, hw::kLcdD3);
#if ROBOT_EYES_ST77916_INIT == 180
  gfx_ = new Arduino_ST77916(bus_, GFX_NOT_DEFINED, 0, ROBOT_EYES_LCD_IPS != 0, 360, 360, 0, 0, 0, 0,
                             st77916_180_init_operations, sizeof(st77916_180_init_operations));
#else
  gfx_ = new Arduino_ST77916(bus_, GFX_NOT_DEFINED, 0, ROBOT_EYES_LCD_IPS != 0, 360, 360, 0, 0, 0, 0,
                             st77916_150_init_operations, sizeof(st77916_150_init_operations));
#endif
  if (!gfx_->begin(hw::kLcdSpiHz)) {
    Serial.println("[display] Arduino_GFX begin() failed");
    return false;
  }
  gfx_->fillScreen(0x0000);
  strip_ = static_cast<uint16_t*>(
      heap_caps_malloc(360 * kStripRows * sizeof(uint16_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
  if (!strip_) {
    Serial.println("[display] could not allocate the DMA strip buffer");
    return false;
  }
  return true;
}

void WaveshareDisplay::present(const Canvas& canvas, const Rect& region) {
  if (!gfx_ || !strip_) return;
  Rect r = Rect::intersect(region, canvas.bounds());
  if (r.empty()) return;
  const int w = r.width();
  const uint16_t* src = canvas.data();
  const int stride = canvas.width();
  // Copy the dirty rectangle from the PSRAM framebuffer into a contiguous
  // internal-RAM strip and send it strip by strip.
  for (int y = r.y0; y < r.y1; y += kStripRows) {
    int rows = r.y1 - y;
    if (rows > kStripRows) rows = kStripRows;
    for (int i = 0; i < rows; ++i) {
      memcpy(strip_ + i * w, src + (y + i) * stride + r.x0, static_cast<size_t>(w) * sizeof(uint16_t));
    }
    gfx_->draw16bitRGBBitmap(static_cast<int16_t>(r.x0), static_cast<int16_t>(y), strip_, static_cast<int16_t>(w),
                             static_cast<int16_t>(rows));
  }
}

}  // namespace re
