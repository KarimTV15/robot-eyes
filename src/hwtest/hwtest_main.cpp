// Hardware bring-up firmware (env "hwtest"). Run this BEFORE the eyes
// firmware on a new board: it checks display, orientation, touch, PSRAM,
// I2C devices and backlight, step by step, with Serial output.
//
// Serial commands (115200 baud):  b = backlight ramp   c = colour test
//                                 o = orientation test  t = touch canvas
//                                 i = I2C scan          m = memory report
#include <Arduino.h>
#include <esp_heap_caps.h>

#include "hardware/esp32/Esp32Board.h"
#include "hardware/esp32/WaveshareBacklight.h"
#include "hardware/esp32/WaveshareDisplay.h"
#include "hardware/esp32/WaveshareTouch.h"
#include "hardware_config.h"

namespace {

re::Esp32Board board;
re::WaveshareDisplay display(board);
re::WaveshareTouch touch(board);
re::WaveshareBacklight backlight;
Arduino_GFX* gfx = nullptr;
bool touchOk = false;

constexpr uint16_t kBlack = 0x0000, kWhite = 0xFFFF, kRed = 0xF800, kGreen = 0x07E0, kBlue = 0x001F,
                   kYellow = 0xFFE0, kCyan = 0x07FF, kMagenta = 0xF81F, kGrey = 0x8410;

void title(const char* text, uint16_t color = kWhite) {
  gfx->setTextColor(color, kBlack);
  gfx->setTextSize(2);
  int16_t x1, y1;
  uint16_t w, h;
  gfx->getTextBounds(text, 0, 0, &x1, &y1, &w, &h);
  gfx->setCursor(180 - static_cast<int>(w) / 2, 172);
  gfx->print(text);
}

void memoryReport() {
  Serial.printf("[mem] PSRAM found: %s, size %u, free %u\n", psramFound() ? "yes" : "NO", ESP.getPsramSize(),
                ESP.getFreePsram());
  Serial.printf("[mem] heap free %u, min free %u, largest internal block %u\n", ESP.getFreeHeap(),
                ESP.getMinFreeHeap(), heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
  Serial.printf("[mem] flash size %u, CPU %u MHz\n", ESP.getFlashChipSize(), getCpuFrequencyMhz());
  // Allocation test: the eyes firmware needs one 259200-byte buffer in PSRAM.
  void* p = heap_caps_malloc(360 * 360 * 2, MALLOC_CAP_SPIRAM);
  Serial.printf("[mem] 360x360 RGB565 framebuffer in PSRAM: %s\n", p ? "OK" : "FAILED");
  if (p) {
    memset(p, 0x5A, 360 * 360 * 2);
    bool ok = true;
    for (int i = 0; i < 360 * 360 * 2; i += 997) ok = ok && static_cast<uint8_t*>(p)[i] == 0x5A;
    Serial.printf("[mem] PSRAM write/read check: %s\n", ok ? "OK" : "FAILED");
    heap_caps_free(p);
  }
}

void colourTest() {
  Serial.println("[test] colour bars: expect RED GREEN BLUE WHITE from top to bottom inside the circle");
  const uint16_t bars[] = {kRed, kGreen, kBlue, kWhite};
  for (int16_t i = 0; i < 4; ++i) gfx->fillRect(0, static_cast<int16_t>(i * 90), 360, 90, bars[i]);
  delay(2500);
  Serial.println("[test] shapes: circles and rectangles");
  gfx->fillScreen(kBlack);
  gfx->drawCircle(180, 180, 179, kWhite);  // must touch the round edge all around
  gfx->drawCircle(180, 180, 170, kGrey);
  gfx->fillCircle(180, 180, 40, kCyan);
  gfx->drawRect(80, 80, 200, 200, kYellow);
  gfx->fillRect(110, 250, 60, 30, kMagenta);
  gfx->fillRect(190, 250, 60, 30, kGreen);
  delay(2500);
  // Timing: full-screen fill rate.
  const uint32_t t0 = micros();
  for (int i = 0; i < 10; ++i) gfx->fillScreen(i & 1 ? kBlack : kGrey);
  Serial.printf("[test] full-screen fill: %.1f ms each\n", (micros() - t0) / 10000.0f);
  gfx->fillScreen(kBlack);
}

void orientationTest() {
  Serial.println("[test] orientation: 'TOP' must be at the top (USB connector side as documented),"
                 " red square top-left, green top-right, blue bottom-left");
  gfx->fillScreen(kBlack);
  gfx->fillRect(70, 70, 40, 40, kRed);     // top-left
  gfx->fillRect(250, 70, 40, 40, kGreen);  // top-right
  gfx->fillRect(70, 250, 40, 40, kBlue);   // bottom-left
  gfx->setTextColor(kWhite);
  gfx->setTextSize(3);
  gfx->setCursor(153, 20);
  gfx->print("TOP");
  gfx->fillTriangle(180, 60, 165, 85, 195, 85, kWhite);
  title("orientation");
  delay(3000);
}

void backlightRamp() {
  Serial.println("[test] backlight ramp 0% -> 100% -> 85%");
  gfx->fillScreen(kWhite);
  for (int i = 0; i <= 100; i += 5) {
    backlight.setLevel(i / 100.0f);
    Serial.printf("  %d%%\n", i);
    delay(120);
  }
  backlight.setLevel(0.85f);
  gfx->fillScreen(kBlack);
}

void touchCanvasIntro() {
  gfx->fillScreen(kBlack);
  gfx->drawCircle(180, 180, 179, kGrey);
  title(touchOk ? "touch me" : "no touch!", touchOk ? kCyan : kRed);
  Serial.println("[test] touch: draw with a finger; raw and calibrated coordinates are printed."
                 " Touch the top edge: y must be near 0. Touch the left edge: x must be near 0.");
}

void scanAll() {
  re::Esp32Board::scanBus(board.mainBus(), "main bus (GPIO11/10)");
  if (!hw::kTouchSharesMainBus) re::Esp32Board::scanBus(board.touchBus(), "touch bus (GPIO1/3)");
  Serial.println("[i2c] expected: 0x20 TCA9554, 0x15 CST816 (touch bus), 0x51 PCF85063 RTC, 0x6B QMI8658 IMU (1.85 only)");
}

bool wasDown = false;
uint32_t lastPrint = 0;

void pollTouch() {
  if (!touchOk) return;
  re::TouchSample s = touch.read();
  if (s.pressed) {
    if (!wasDown) Serial.printf("[touch] DOWN  raw(%d,%d) -> (%d,%d)\n", touch.rawX(), touch.rawY(), s.x, s.y);
    gfx->fillCircle(s.x, s.y, 4, kCyan);
    if (millis() - lastPrint > 100) {
      Serial.printf("[touch] move  raw(%d,%d) -> (%d,%d) fingers %u\n", touch.rawX(), touch.rawY(), s.x, s.y,
                    touch.fingers());
      lastPrint = millis();
    }
  } else if (wasDown) {
    Serial.printf("[touch] UP    last (%d,%d), i2c errors so far %u\n", s.x, s.y, touch.errorCount());
  }
  wasDown = s.pressed;
}

}  // namespace

void setup() {
  Serial.begin(115200);
  const uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) delay(10);
  Serial.println("\n=== Robot Eyes hardware test ===");
#if defined(ROBOT_EYES_BOARD_185C)
  Serial.println("board variant: ESP32-S3-Touch-LCD-1.85C");
#else
  Serial.println("board variant: ESP32-S3-Touch-LCD-1.85");
#endif
  memoryReport();

  backlight.begin();
  Serial.printf("[board] I2C + TCA9554: %s\n", board.begin() ? "OK" : "FAILED");
  scanAll();
  if (!display.begin()) {
    Serial.println("[display] init FAILED - stopping");
    for (;;) delay(1000);
  }
  gfx = display.gfx();
  backlight.setLevel(0.85f);
  Serial.println("[display] init OK");
  touchOk = touch.begin();
  Serial.printf("[touch] init: %s (chip id 0x%02X)\n", touchOk ? "OK" : "FAILED", touch.chipId());

  colourTest();
  orientationTest();
  backlightRamp();
  touchCanvasIntro();
  Serial.println("Commands: b=backlight c=colour o=orientation t=touch i=i2c m=memory");
}

void loop() {
  while (Serial.available() > 0) {
    switch (Serial.read()) {
      case 'b': backlightRamp(); touchCanvasIntro(); break;
      case 'c': colourTest(); touchCanvasIntro(); break;
      case 'o': orientationTest(); touchCanvasIntro(); break;
      case 't': touchCanvasIntro(); break;
      case 'i': scanAll(); break;
      case 'm': memoryReport(); break;
      default: break;
    }
  }
  pollTouch();
  delay(8);
}
