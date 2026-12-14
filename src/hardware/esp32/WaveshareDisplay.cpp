#include "WaveshareDisplay.h"

#include <driver/gpio.h>
#include <esp_heap_caps.h>

#include <cstring>

#include "Esp32Board.h"
#include "hardware_config.h"

namespace re {

namespace {

// RGB565 as the panel expects it: high byte first. Two pixels per 32-bit word.
inline void copySwapped(uint16_t* dst, const uint16_t* src, int n) {
  int i = 0;
  if ((reinterpret_cast<uintptr_t>(src) & 3u) == 0 && (reinterpret_cast<uintptr_t>(dst) & 3u) == 0) {
    const uint32_t* s = reinterpret_cast<const uint32_t*>(src);
    uint32_t* d = reinterpret_cast<uint32_t*>(dst);
    for (; i + 1 < n; i += 2) {
      const uint32_t w = *s++;
      *d++ = ((w & 0x00FF00FFu) << 8) | ((w >> 8) & 0x00FF00FFu);
    }
  }
  for (; i < n; ++i) dst[i] = static_cast<uint16_t>((src[i] << 8) | (src[i] >> 8));
}

}  // namespace

bool WaveshareDisplay::begin() {
  board_.resetLcd();
  // QSPI data lines: D0 = MOSI, D1 = MISO, D2 = WP, D3 = HD. Shared interface:
  // Arduino_GFX takes the bus only while it sends commands, so our DMA device
  // on the same SPI host can take it for the pixel data.
  bus_ = new Arduino_ESP32QSPI(hw::kLcdCs, hw::kLcdSck, hw::kLcdD0, hw::kLcdD1, hw::kLcdD2, hw::kLcdD3, true);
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
  if (!beginDma()) Serial.println("[display] DMA path unavailable - using the slower Arduino_GFX transfer");
  return true;
}

bool WaveshareDisplay::beginDma() {
  for (Chunk& c : chunks_) {
    c.pixels = static_cast<uint16_t*>(
        heap_caps_aligned_alloc(16, kChunkPixels * sizeof(uint16_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    if (!c.pixels) return false;
  }
  spi_device_interface_config_t dev = {};
  dev.command_bits = 8;
  dev.address_bits = 24;
  dev.mode = 0;
  dev.clock_source = SPI_CLK_SRC_DEFAULT;
  dev.clock_speed_hz = hw::kLcdSpiHz;
  dev.spics_io_num = -1;  // chip select is driven by hand, as Arduino_GFX does
  dev.flags = SPI_DEVICE_HALFDUPLEX;
  dev.queue_size = 2;
  return spi_bus_add_device(SPI2_HOST, &dev, &dma_) == ESP_OK;
}

void WaveshareDisplay::present(const Canvas& canvas, const Rect& region) {
  if (!gfx_) return;
  const Rect r = Rect::intersect(region, canvas.bounds());
  if (r.empty()) return;
  if (!dma_) {
    presentFallback(canvas, r);
    return;
  }
  const int w = r.width();
  const int rowsPerChunk = kChunkPixels / w;
  const uint16_t* src = canvas.data();
  const int stride = canvas.width();

  // Column/row window and RAMWR through Arduino_GFX (it caches the window).
  gfx_->startWrite();
  gfx_->writeAddrWindow(static_cast<int16_t>(r.x0), static_cast<int16_t>(r.y0), static_cast<uint16_t>(w),
                        static_cast<uint16_t>(r.height()));
  gfx_->endWrite();

  spi_device_acquire_bus(dma_, portMAX_DELAY);
  gpio_set_level(static_cast<gpio_num_t>(hw::kLcdCs), 0);
  int inFlight = 0;
  int next = 0;
  bool first = true;
  for (int y = r.y0; y < r.y1; y += rowsPerChunk) {
    const int rows = (r.y1 - y < rowsPerChunk) ? r.y1 - y : rowsPerChunk;
    if (inFlight == 2) {  // both buffers on the wire: wait for the older one
      spi_transaction_t* done = nullptr;
      spi_device_get_trans_result(dma_, &done, portMAX_DELAY);
      --inFlight;
    }
    Chunk& c = chunks_[next];
    for (int i = 0; i < rows; ++i) copySwapped(c.pixels + i * w, src + (y + i) * stride + r.x0, w);
    std::memset(&c.trans, 0, sizeof(c.trans));
    if (first) {
      // QSPI "write memory" (0x32) with RAMWR (0x2C) in the address field.
      c.trans.base.flags = SPI_TRANS_MODE_QIO;
      c.trans.base.cmd = 0x32;
      c.trans.base.addr = 0x003C00;
      first = false;
    } else {
      // Continuation of the same RAMWR: data only.
      c.trans.base.flags =
          SPI_TRANS_MODE_QIO | SPI_TRANS_VARIABLE_CMD | SPI_TRANS_VARIABLE_ADDR | SPI_TRANS_VARIABLE_DUMMY;
    }
    c.trans.base.tx_buffer = c.pixels;
    c.trans.base.length = static_cast<size_t>(rows) * w * 16;
    spi_device_queue_trans(dma_, &c.trans.base, portMAX_DELAY);
    ++inFlight;
    next ^= 1;
  }
  while (inFlight-- > 0) {
    spi_transaction_t* done = nullptr;
    spi_device_get_trans_result(dma_, &done, portMAX_DELAY);
  }
  gpio_set_level(static_cast<gpio_num_t>(hw::kLcdCs), 1);
  spi_device_release_bus(dma_);
}

void WaveshareDisplay::presentFallback(const Canvas& canvas, const Rect& r) {
  const int w = r.width();
  const int rowsPerChunk = kChunkPixels / w;
  const uint16_t* src = canvas.data();
  const int stride = canvas.width();
  uint16_t* strip = chunks_[0].pixels;
  if (!strip) return;
  for (int y = r.y0; y < r.y1; y += rowsPerChunk) {
    const int rows = (r.y1 - y < rowsPerChunk) ? r.y1 - y : rowsPerChunk;
    for (int i = 0; i < rows; ++i)
      std::memcpy(strip + i * w, src + (y + i) * stride + r.x0, static_cast<size_t>(w) * sizeof(uint16_t));
    gfx_->draw16bitRGBBitmap(static_cast<int16_t>(r.x0), static_cast<int16_t>(y), strip, static_cast<int16_t>(w),
                             static_cast<int16_t>(rows));
  }
}

}  // namespace re
