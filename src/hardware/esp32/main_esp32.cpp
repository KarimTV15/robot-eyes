// ESP32-S3 firmware entry point. Uses exactly the same App (behavior, gesture,
// emotion, rendering engine) as the desktop emulator; only the platform
// objects below are ESP32-specific.
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <LittleFS.h>

#include <new>

#include "AmsClient.h"
#include "AsyncFileStore.h"
#include "Esp32BleTransport.h"
#include "Esp32Bench.h"
#include "Esp32CoverService.h"
#include "Esp32Board.h"
#include "Esp32Platform.h"
#include "Esp32Settings.h"
#include "Esp32Storage.h"
#include "Esp32Worker.h"
#include "WaveshareBacklight.h"
#include "WaveshareDisplay.h"
#include "WaveshareTouch.h"
#include "app_config.h"
#include "config.h"
#include "sync/RobotLink.h"
#include "system/App.h"
#include "todo/DualSlotStore.h"

namespace {

re::Esp32Board board;
re::WaveshareDisplay display(board);
re::WaveshareTouch touch(board);
re::WaveshareBacklight backlight;
re::Esp32Clock clockSrc;
re::SerialOutput serialOut;
re::Esp32Worker renderWorker;
re::Esp32SystemInfo* sysInfo = nullptr;
re::App* app = nullptr;
uint16_t* framebuffer = nullptr;

// To-do sync (BLE_PROTOCOL.md). Large buffers live in PSRAM.
re::LittleFsFiles littleFs;
re::DualSlotStore* todoStore = nullptr;
re::AsyncFileStore* asyncStore = nullptr;
re::RobotLink* robotLink = nullptr;
re::Esp32BleTransport* ble = nullptr;
re::AmsClient ams;  // the iPhone's music (Apple Media Service)
bool amsStarted = false;
re::Esp32CoverService* covers = nullptr;  // Spotify covers over Wi-Fi (SPOTIFY_COVER.md)

template <typename T>
T* psramNew() {
  void* p = heap_caps_malloc(sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? new (p) T() : nullptr;
}

// Storage, sync engine and BLE. Failure here never stops the eyes.
void setupTodo() {
  if (!littleFs.begin()) {
    Serial.println("[todo] LittleFS mount failed - tasks will not survive a reboot");
  } else {
    Serial.printf("[todo] LittleFS %u / %u bytes used\n", static_cast<unsigned>(littleFs.usedBytes()),
                  static_cast<unsigned>(littleFs.totalBytes()));
  }
  const size_t scratchSize = re::DualSlotStore::kHeaderSize + re::todocodec::maxEncodedSize();
  auto* scratch = static_cast<uint8_t*>(heap_caps_malloc(scratchSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  auto* mem = psramNew<re::RobotLinkMemory>();
  if (!scratch || !mem) {
    Serial.println("[todo] PSRAM allocation failed - to-do list disabled");
    return;
  }
  todoStore = new re::DualSlotStore(littleFs, "/todo", scratch, scratchSize);
  asyncStore = new re::AsyncFileStore(*todoStore);
  if (!asyncStore->begin()) Serial.println("[todo] save task missing - list writes block rendering");
  robotLink = new re::RobotLink(*mem, *asyncStore);
  // Album covers from the phone app: 4 x 96x96 RGB565 (~74 KB) in PSRAM.
  if (auto* artMem = psramNew<re::ArtworkMemory>()) robotLink->setArtwork(new re::ArtworkStore(*artMem));
  else Serial.println("[media] PSRAM allocation for covers failed - no album covers");
  if (!robotLink->begin(millis(), esp_random()))
    Serial.println("[todo] stored list unreadable - starting empty (old slots kept until next sync)");
  Serial.printf("[todo] %d tasks loaded, revision %u, PSRAM free %u\n", robotLink->state().count,
                static_cast<unsigned>(robotLink->state().revision), ESP.getFreePsram());
  ble = new re::Esp32BleTransport(*robotLink);
  if (!ble->begin()) {
    Serial.println("[ble] start failed - list still shown offline");
    return;
  }
  amsStarted = ams.begin();
  if (!amsStarted) Serial.println("[ams] media client unavailable - music section shows no data");
}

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
  p.forgetBonds = [] { return ble != nullptr && ble->forgetBonds(); };
  static re::Esp32Settings settings;
  if (settings.begin()) {
    p.settings = &settings;
    covers = new re::Esp32CoverService(settings);
    if (covers->begin()) p.net = covers;
    else Serial.println("[net] cover service unavailable");
  } else {
    Serial.println("[settings] NVS unavailable - drink interval resets on restart");
  }
  if (renderWorker.begin()) p.worker = &renderWorker;
  else Serial.println("[render] second core unavailable - rendering on one core");

  setupTodo();

  app = new re::App(p, framebuffer, esp_random());
  if (robotLink) app->attachTodo(robotLink);
  if (amsStarted) app->attachMedia(&ams);
  app->begin(true);
  Serial.printf("[mem] heap free %u (min %u), PSRAM free %u\n", ESP.getFreeHeap(), ESP.getMinFreeHeap(),
                ESP.getFreePsram());
  Serial.println("Type 'help' for commands.");
}

// How long one worst-case task snapshot write takes (it runs on the render
// loop when a sync commits). Uses a temporary file that is removed again.
void benchStorage() {
  if (!littleFs.mounted()) return;
  constexpr size_t kSize = 22 * 1024;
  auto* data = static_cast<uint8_t*>(heap_caps_malloc(kSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!data) return;
  for (size_t i = 0; i < kSize; ++i) data[i] = static_cast<uint8_t>(i * 31u);
  const uint32_t t0 = micros();
  const bool ok = littleFs.writeFile("/benchtmp", data, kSize);
  const uint32_t t1 = micros();
  LittleFS.remove("/benchtmp");
  heap_caps_free(data);
  Serial.printf("[bench] write 22 KB snapshot file: %s, %.1f ms\n", ok ? "ok" : "FAILED", (t1 - t0) / 1000.0f);
}

// Intercepts the diagnostic "bench" line; everything else goes to the console.
void feedSerial(char c) {
  static char line[8];
  static uint8_t len = 0;
  if (c == '\n' || c == '\r') {
    if (len == 5 && memcmp(line, "bench", 5) == 0) {
      len = 0;
      re::runBench(display, framebuffer);
      benchStorage();
      app->benchScreens();
      app->forceFullRedraw();
      return;
    }
    len = 0;
  } else if (len < sizeof(line)) {
    line[len++] = c;
  } else {
    len = sizeof(line);  // too long: never "bench"
  }
  app->feedConsoleChar(c);
}

void loop() {
  while (Serial.available() > 0) feedSerial(static_cast<char>(Serial.read()));
  if (ble) ble->poll(millis());  // BLE events -> RobotLink (non-blocking)
  if (amsStarted) ams.update(millis());
  if (covers && amsStarted && robotLink && robotLink->artwork()) {
    static re::MediaState media;  // ~400 bytes: off the loop stack
    static uint32_t lastCoverMs = 0;
    const uint32_t now = millis();
    if (now - lastCoverMs >= 100) {
      lastCoverMs = now;
      ams.snapshot(media);
      covers->update(now, robotLink->artwork(), media);
    }
  }
  if (!app->tick()) {
    // Nothing to render right now: yield the CPU (also lowers power in sleep).
    delay(1);
  }
}
