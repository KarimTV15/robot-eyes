// ESP32-S3 firmware entry point. Uses exactly the same App (behavior, gesture,
// emotion, rendering engine) as the desktop emulator; only the platform
// objects below are ESP32-specific.
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_random.h>

#include "Esp32Board.h"
#include "Esp32Platform.h"
#include "WaveshareBacklight.h"
#include "WaveshareDisplay.h"
#include "WaveshareTouch.h"
#include "app_config.h"
#include "config.h"
#include "system/App.h"

namespace {

re::Esp32Board board;
re::WaveshareDisplay display(board);
re::WaveshareTouch touch(board);
re::WaveshareBacklight backlight;
re::Esp32Clock clockSrc;
re::SerialOutput serialOut;
re::Esp32SystemInfo* sysInfo = nullptr;
re::App* app = nullptr;
uint16_t* framebuffer = nullptr;

[[noreturn]] void halt(const char* why) {
  for (;;) {
    Serial.printf("[fatal] %s\n", why);
    delay(2000);
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  const uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 1500) delay(10);  // USB-CDC: give the host a moment
  Serial.printf("\nRobot Eyes %s (ESP32-S3)\n", ROBOT_EYES_VERSION);

  if (!psramFound()) halt("PSRAM not found - check board_build.arduino.memory_type = qio_opi");
  Serial.printf("[mem] PSRAM %u bytes, free %u; heap free %u\n", ESP.getPsramSize(), ESP.getFreePsram(),
                ESP.getFreeHeap());

  // One full RGB565 framebuffer in PSRAM (360*360*2 = 259200 bytes). Only
  // dirty rectangles are sent to the panel, so a second buffer is not needed.
  const size_t fbBytes = static_cast<size_t>(cfg::kDisplayWidth) * cfg::kDisplayHeight * sizeof(uint16_t);
  framebuffer = static_cast<uint16_t*>(heap_caps_malloc(fbBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!framebuffer) halt("framebuffer allocation in PSRAM failed");
  Serial.printf("[mem] framebuffer %u bytes in PSRAM, PSRAM free now %u\n", static_cast<unsigned>(fbBytes),
                ESP.getFreePsram());

  backlight.begin();  // off until the first frame is drawn
  if (!board.begin()) halt("IO expander (TCA9554) missing - LCD reset impossible");
  if (!display.begin()) halt("display init failed");
  if (!touch.begin()) Serial.println("[touch] continuing without touch (serial commands still work)");

  re::Platform p;
  p.display = &display;
  p.touch = &touch;
  p.backlight = &backlight;
  p.clock = &clockSrc;
  p.out = &serialOut;
  sysInfo = new re::Esp32SystemInfo(framebuffer);
  p.system = sysInfo;

  app = new re::App(p, framebuffer, esp_random());
  app->begin(true);
  Serial.println("Type 'help' for commands.");
}

void loop() {
  while (Serial.available() > 0) app->feedConsoleChar(static_cast<char>(Serial.read()));
  if (!app->tick()) {
    // Nothing to render right now: yield the CPU (also lowers power in sleep).
    delay(1);
  }
}
