// IDisplay for the ST77916 360x360 QSPI panel.
//
// Arduino_GFX initializes the panel and sets the address window. Pixel data
// does NOT go through Arduino_GFX: its writePixels() byte-swaps 1024 pixels
// at a time and then waits for each SPI transfer, which measured 6.7 MB/s on
// the board (PERFORMANCE_REPORT.md). present() instead queues large DMA
// transfers from two internal-RAM buffers in turn, so the CPU byte-swaps the
// next chunk while the previous one is on the wire.
#pragma once

#include <Arduino_GFX_Library.h>
#include <driver/spi_master.h>

#include "../../common/IDisplay.h"

// Which ST77916 init sequence of Arduino_GFX to use (150 verified on a 1.85C).
#ifndef ROBOT_EYES_ST77916_INIT
#define ROBOT_EYES_ST77916_INIT 150
#endif
// Panel colour inversion (IPS panels usually need it).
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
  // One DMA transfer: the SPI bus that Arduino_GFX sets up allows
  // 1024 * 16 + 8 bytes per transaction.
  static constexpr int kChunkPixels = 8192;

  struct Chunk {
    spi_transaction_ext_t trans;
    uint16_t* pixels = nullptr;  // big-endian RGB565, DMA-capable internal RAM
  };

  bool beginDma();
  void presentFallback(const Canvas& canvas, const Rect& r);

  Esp32Board& board_;
  Arduino_DataBus* bus_ = nullptr;
  Arduino_ST77916* gfx_ = nullptr;
  spi_device_handle_t dma_ = nullptr;
  Chunk chunks_[2];
};

}  // namespace re
