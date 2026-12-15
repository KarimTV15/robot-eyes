// Album covers from Spotify over Wi-Fi (SPOTIFY_COVER.md). ESP32 only.
//
// A low-priority FreeRTOS task on core 0 (below the render worker) connects
// to a stored Wi-Fi network (home network or the iPhone's hotspot) when the
// robot shows a track it has no cover for, asks the Spotify Web API what
// the signed-in account plays, checks it is the same track the iPhone
// reports over AMS, downloads the cover JPEG, decodes it (esp_new_jpeg) and
// scales it to 96x96 RGB565. The main loop hands the result to the
// ArtworkStore; the render loop never waits for the network.
//
// Nothing runs until Wi-Fi and the Spotify login are set up (setup page or
// "wifi add" / "spotify set" on the serial console). If the last restart
// was a crash, the task is not started for that boot.
#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <cstdint>

#include "common/INetService.h"
#include "media/Artwork.h"
#include "media/Media.h"
#include "media/SpotifyCover.h"

namespace re {

class Esp32Settings;

class Esp32CoverService : public INetService {
 public:
  explicit Esp32CoverService(Esp32Settings& settings) : settings_(settings) {}

  // Loads the stored networks and login; starts the task if both exist.
  bool begin();
  // Main loop (cheap, never blocks): tells the task which track needs a
  // cover and stores a finished cover.
  void update(uint32_t nowMs, ArtworkStore* art, const MediaState& media);
  void command(const char* line, IOutput& out) override;

 private:
  struct Config {
    int nets = 0;
    char ssid[kWifiMaxNetworks][33] = {};
    char pass[kWifiMaxNetworks][64] = {};
    char client[65] = {};
    char refresh[257] = {};
  };

  static void taskEntry(void* self);
  void taskLoop();
  bool configured(const Config& c) const { return c.nets > 0 && c.client[0] && c.refresh[0]; }
  void startTask(uint32_t delayMs);
  void saveNetworks();
  void saveLogin();
  void printStatus(IOutput& out);

  // Task side (only the task touches these).
  bool connectWifi();
  void disconnectWifi();
  bool refreshToken(bool& loginRejected, uint32_t& expiresIn);
  PlayingResult queryPlaying(uint32_t& retryAfter);
  bool fetchImage();
  int request(const char* url, const char* auth, const char* form, uint8_t* buf, size_t cap, size_t& len,
              uint32_t* retryAfter);

  Esp32Settings& settings_;
  SemaphoreHandle_t mtx_ = nullptr;
  TaskHandle_t task_ = nullptr;
  bool blockedByCrash_ = false;
  uint32_t startDelayMs_ = 0;

  // Shared (under mtx_).
  Config cfg_;
  uint32_t cfgVersion_ = 0;
  uint32_t wantKey_ = 0;
  char wantTitle_[96] = {};
  char wantArtist_[80] = {};
  uint32_t fetchingKey_ = 0;
  CoverStatus status_ = CoverStatus::NotSetUp;
  bool wifiUp_ = false;
  char wifiSsid_[33] = {};
  char wifiIp_[16] = {};
  uint32_t delivered_ = 0;
  uint32_t gaveUp_ = 0;
  bool coverReady_ = false;
  uint32_t coverKey_ = 0;
  uint16_t* coverPx_ = nullptr;  // kArtPixels, PSRAM
  bool refreshChanged_ = false;
  char lastError_[64] = {};

  // Main loop side.
  uint32_t lastUpdateMs_ = 0;

  // Task side.
  Config taskCfg_;
  CoverAgent agent_;
  int lastGoodNet_ = 0;
  char access_[512] = {};
  char imageUrl_[192] = {};
  uint8_t* body_ = nullptr;  // JSON responses, PSRAM
  uint8_t* jpeg_ = nullptr;  // cover download, PSRAM
};

}  // namespace re
