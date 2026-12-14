// IDisplay for the ST77916 360x360 QSPI panel, via Arduino_GFX.
#pragma once

#include <Arduino_GFX_Library.h>

#include "../../common/IDisplay.h"

// Which ST77916 init sequence of Arduino_GFX to use. The Waveshare vendor
// table is closest to "150" (see HARDWARE_REFERENCE.md); unverified on
// hardware. Override with -DROBOT_EYES_ST77916_INIT=180 if the image is wrong.
#ifndef ROBOT_EYES_ST77916_INIT
#define ROBOT_EYES_ST77916_INIT 150
#endif
// Panel colour inversion (IPS panels usually need it). Unverified.
#ifndef ROBOT_EYES_LCD_IPS
#define ROBOT_EYES_LCD_IPS 1
#endif

namespace re {

class Esp32Board;

class WaveshareDisplay : public IDisplay {
 public:
  explicit WaveshareDisplay(Esp32Board& board) : board_(board) {}

  bool begin();
  int width() const override { return 360; }
  int height() const override { return 360; }
  void present(const Canvas& canvas, const Rect& region) override;

  Arduino_GFX* gfx() { return gfx_; }

 private:
  static constexpr int kStripRows = 24;

  Esp32Board& board_;
  Arduino_DataBus* bus_ = nullptr;
  Arduino_GFX* gfx_ = nullptr;
  uint16_t* strip_ = nullptr;  // DMA-capable internal RAM
};

}  // namespace re
