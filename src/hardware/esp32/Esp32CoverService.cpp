#include "Esp32CoverService.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_jpeg_dec.h>
#include <esp_system.h>

#include <cstdio>
#include <cstring>

#include "Esp32Settings.h"
#include "common/IOutput.h"

namespace re {

namespace {

constexpr uint32_t kTaskStack = 12288;
constexpr UBaseType_t kTaskPriority = 1;  // below the render worker (2) on core 0
constexpr BaseType_t kTaskCore = 0;
constexpr uint32_t kBootDelayMs = 6000;   // let BLE and the eyes settle first
constexpr size_t kBodyCap = 64 * 1024;
constexpr size_t kJpegCap = 512 * 1024;
constexpr uint32_t kWifiConnectMs = 12000;
constexpr uint32_t kHttpTimeoutMs = 10000;

const char* const kTokenUrl = "https://accounts.spotify.com/api/token";
const char* const kPlayingUrl = "https://api.spotify.com/v1/me/player/currently-playing?additional_types=episode";

class Lock {
 public:
  explicit Lock(SemaphoreHandle_t m) : m_(m) { xSemaphoreTake(m_, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(m_); }

 private:
  SemaphoreHandle_t m_;
};

// Collects an HTTP body into a fixed buffer (HTTPClient::writeToStream
// handles Content-Length and chunked transfer).
class BufSink : public Stream {
 public:
  BufSink(uint8_t* buf, size_t cap) : buf_(buf), cap_(cap) {}
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* d, size_t n) override {
    if (len_ + n > cap_) {
      overflow_ = true;
      return 0;
    }
    std::memcpy(buf_ + len_, d, n);
    len_ += n;
    return n;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
  size_t length() const { return len_; }
  bool overflow() const { return overflow_; }

 private:
  uint8_t* buf_;
  size_t cap_;
  size_t len_ = 0;
  bool overflow_ = false;
};

void urlEncode(const char* s, char*& w, const char* end) {
  static const char* const kHex = "0123456789ABCDEF";
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p && w + 4 < end; ++p) {
    const unsigned char c = *p;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
        c == '.' || c == '~') {
      *w++ = static_cast<char>(c);
    } else {
      *w++ = '%';
      *w++ = kHex[c >> 4];
      *w++ = kHex[c & 15];
    }
  }
  *w = '\0';
}

void keyName(char* out, size_t cap, int i, char kind) { std::snprintf(out, cap, "w%d%c", i, kind); }

bool decodeCover(const uint8_t* jpg, size_t len, uint16_t* out) {
  jpeg_dec_config_t cfg = DEFAULT_JPEG_DEC_CONFIG();
  cfg.output_type = JPEG_PIXEL_FORMAT_RGB888;
  jpeg_dec_handle_t h = nullptr;
  if (jpeg_dec_open(&cfg, &h) != JPEG_ERR_OK) return false;
  jpeg_dec_io_t io = {};
  io.inbuf = const_cast<uint8_t*>(jpg);
  io.inbuf_len = static_cast<int>(len);
  jpeg_dec_header_info_t info = {};
  bool ok = false;
  uint8_t* rgb = nullptr;
  if (jpeg_dec_parse_header(h, &io, &info) == JPEG_ERR_OK && info.width >= 16 && info.height >= 16 &&
      info.width <= 1024 && info.height <= 1024) {
    int outLen = 0;
    if (jpeg_dec_get_outbuf_len(h, &outLen) == JPEG_ERR_OK && outLen >= info.width * info.height * 3) {
      rgb = static_cast<uint8_t*>(heap_caps_aligned_alloc(16, outLen, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
      if (rgb) {
        io.outbuf = rgb;
        if (jpeg_dec_process(h, &io) == JPEG_ERR_OK) {
          scaleCoverRgb888(rgb, info.width, info.height, out, proto::kArtSize);
          ok = true;
        }
      }
    }
  }
  jpeg_dec_close(h);
  if (rgb) heap_caps_free(rgb);
  return ok;
}

}  // namespace

// ------------------------------------------------------------ main loop

bool Esp32CoverService::begin() {
  mtx_ = xSemaphoreCreateMutex();
  coverPx_ = static_cast<uint16_t*>(heap_caps_malloc(sizeof(uint16_t) * kArtPixels, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!mtx_ || !coverPx_) return false;

  Config c;
  const int n = static_cast<int>(settings_.getU32("wn", 0));
  for (int i = 0; i < n && i < kWifiMaxNetworks; ++i) {
    char k[8];
    keyName(k, sizeof(k), i, 's');
    if (!settings_.getStr(k, c.ssid[c.nets], sizeof(c.ssid[0]))) continue;
    keyName(k, sizeof(k), i, 'p');
    settings_.getStr(k, c.pass[c.nets], sizeof(c.pass[0]));
    ++c.nets;
  }
  settings_.getStr("spc", c.client, sizeof(c.client));
  settings_.getStr("spr", c.refresh, sizeof(c.refresh));
  {
    Lock l(mtx_);
    cfg_ = c;
    ++cfgVersion_;
  }

  const esp_reset_reason_t why = esp_reset_reason();
  blockedByCrash_ = why == ESP_RST_PANIC || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT || why == ESP_RST_WDT;
  Serial.printf("[net] %d Wi-Fi network(s), Spotify login %s\n", c.nets, c.refresh[0] ? "stored" : "missing");
  if (!configured(c)) return true;
  if (blockedByCrash_) {
    Serial.println("[net] the last restart was a crash: Spotify covers paused until the next restart");
    return true;
  }
  startTask(kBootDelayMs);
  return true;
}

void Esp32CoverService::startTask(uint32_t delayMs) {
  if (task_ || blockedByCrash_) return;
  if (!body_) body_ = static_cast<uint8_t*>(heap_caps_malloc(kBodyCap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!jpeg_) jpeg_ = static_cast<uint8_t*>(heap_caps_malloc(kJpegCap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!body_ || !jpeg_) {
    Serial.println("[net] PSRAM for downloads missing - Spotify covers off");
    return;
  }
  startDelayMs_ = delayMs;
  if (xTaskCreatePinnedToCore(&Esp32CoverService::taskEntry, "covers", kTaskStack, this, kTaskPriority, &task_,
                              kTaskCore) != pdPASS) {
    task_ = nullptr;
    Serial.println("[net] could not start the cover task");
  }
}

void Esp32CoverService::update(uint32_t nowMs, ArtworkStore* art, const MediaState& media) {
  if (!mtx_ || !art) return;
  if (nowMs - lastUpdateMs_ < 100) return;
  lastUpdateMs_ = nowMs;

  // The track the music screen shows (same key RobotLink derives from AMS).
  const uint32_t key = art->currentKey();
  const bool real = media.status == MediaSourceStatus::Ready && media.hasTrack;
  const bool sameTrack = real && artworkKey(media.artist, media.album, media.title) == key;
  const bool need = key != 0 && sameTrack && art->needsCover();

  uint32_t fetching = 0, coverKey = 0;
  bool ready = false, saveRefresh = false;
  char refresh[sizeof(cfg_.refresh)];
  {
    Lock l(mtx_);
    if (need) {
      if (wantKey_ != key) {
        wantKey_ = key;
        std::snprintf(wantTitle_, sizeof(wantTitle_), "%s", media.title);
        std::snprintf(wantArtist_, sizeof(wantArtist_), "%s", media.artist);
      }
    } else {
      wantKey_ = 0;
    }
    fetching = fetchingKey_;
    ready = coverReady_;
    coverKey = coverKey_;
    if (refreshChanged_) {
      std::snprintf(refresh, sizeof(refresh), "%s", cfg_.refresh);
      refreshChanged_ = false;
      saveRefresh = true;
    }
  }
  art->setLocalFetch(key != 0 && fetching == key, nowMs);
  if (ready) {
    art->storePixels(coverKey, coverPx_, nowMs);
    Lock l(mtx_);
    coverReady_ = false;
  }
  // Spotify may hand out a new refresh token: keep it over a restart.
  if (saveRefresh) settings_.setStr("spr", refresh);
}

void Esp32CoverService::saveNetworks() {
  // A copy: the task may update the refresh token in cfg_ meanwhile.
  static Config c;
  {
    Lock l(mtx_);
    c = cfg_;
  }
  settings_.setU32("wn", static_cast<uint32_t>(c.nets));
  for (int i = 0; i < kWifiMaxNetworks; ++i) {
    char ks[8], kp[8];
    keyName(ks, sizeof(ks), i, 's');
    keyName(kp, sizeof(kp), i, 'p');
    if (i < c.nets) {
      settings_.setStr(ks, c.ssid[i]);
      settings_.setStr(kp, c.pass[i]);
    } else {
      settings_.remove(ks);
      settings_.remove(kp);
    }
  }
}

void Esp32CoverService::saveLogin() {
  static Config c;
  {
    Lock l(mtx_);
    c = cfg_;
  }
  if (c.refresh[0]) {
    settings_.setStr("spc", c.client);
    settings_.setStr("spr", c.refresh);
  } else {
    settings_.remove("spc");
    settings_.remove("spr");
  }
}

void Esp32CoverService::command(const char* line, IOutput& out) {
  NetCommand c;
  char err[128];
  if (!parseNetCommand(line, c, err, sizeof(err))) {
    if (err[0]) {
      out.write("ERR ");
      out.write(err);
      out.write("\n");
    }
    return;
  }
  if (!mtx_) {
    out.write("ERR network service not started\n");
    return;
  }
  char buf[160];
  bool changed = false;
  switch (c.type) {
    case NetCommandType::WifiStatus:
    case NetCommandType::SpotifyStatus:
      printStatus(out);
      return;
    case NetCommandType::WifiAdd: {
      Lock l(mtx_);
      int slot = -1;
      for (int i = 0; i < cfg_.nets; ++i)
        if (std::strcmp(cfg_.ssid[i], c.a) == 0) slot = i;  // same name: new password
      if (slot < 0) {
        if (cfg_.nets >= kWifiMaxNetworks) {
          out.write("ERR wifi: already 3 networks stored - 'wifi clear' first\n");
          return;
        }
        slot = cfg_.nets++;
      }
      std::snprintf(cfg_.ssid[slot], sizeof(cfg_.ssid[0]), "%s", c.a);
      std::snprintf(cfg_.pass[slot], sizeof(cfg_.pass[0]), "%s", c.b);
      ++cfgVersion_;
      changed = true;
      std::snprintf(buf, sizeof(buf), "OK wifi: network %d \"%s\" stored (%d of %d)\n", slot + 1, c.a, cfg_.nets,
                    kWifiMaxNetworks);
      break;
    }
    case NetCommandType::WifiClear: {
      Lock l(mtx_);
      for (int i = 0; i < kWifiMaxNetworks; ++i) {
        cfg_.ssid[i][0] = '\0';
        cfg_.pass[i][0] = '\0';
      }
      cfg_.nets = 0;
      ++cfgVersion_;
      changed = true;
      std::snprintf(buf, sizeof(buf), "OK wifi: all networks forgotten\n");
      break;
    }
    case NetCommandType::SpotifySet: {
      Lock l(mtx_);
      std::snprintf(cfg_.client, sizeof(cfg_.client), "%s", c.a);
      std::snprintf(cfg_.refresh, sizeof(cfg_.refresh), "%s", c.b);
      refreshChanged_ = false;
      ++cfgVersion_;
      changed = true;
      std::snprintf(buf, sizeof(buf), "OK spotify: login stored\n");
      break;
    }
    case NetCommandType::SpotifyOff: {
      Lock l(mtx_);
      cfg_.client[0] = '\0';
      cfg_.refresh[0] = '\0';
      refreshChanged_ = false;
      ++cfgVersion_;
      changed = true;
      std::snprintf(buf, sizeof(buf), "OK spotify: login forgotten\n");
      break;
    }
    case NetCommandType::None:
      return;
  }
  if (!changed) return;
  // NVS writes happen here, on the main loop, only on a command.
  if (c.type == NetCommandType::WifiAdd || c.type == NetCommandType::WifiClear) saveNetworks();
  else saveLogin();
  out.write(buf);
  bool ready;
  {
    Lock l(mtx_);
    ready = configured(cfg_);
  }
  if (ready) {
    if (blockedByCrash_) out.write("NOTE the last restart was a crash: covers start after the next restart\n");
    else startTask(500);
  }
}

void Esp32CoverService::printStatus(IOutput& out) {
  char buf[200];
  Lock l(mtx_);
  std::snprintf(buf, sizeof(buf), "spotify: %s | login %s | covers fetched %lu, not found %lu\n",
                task_ ? coverStatusName(status_) : (blockedByCrash_ ? "paused (last restart was a crash)"
                                                               : coverStatusName(CoverStatus::NotSetUp)),
                cfg_.refresh[0] ? "stored" : "missing", static_cast<unsigned long>(delivered_),
                static_cast<unsigned long>(gaveUp_));
  out.write(buf);
  if (lastError_[0]) {
    std::snprintf(buf, sizeof(buf), "spotify: last error: %s\n", lastError_);
    out.write(buf);
  }
  std::snprintf(buf, sizeof(buf), "wifi: %d of %d networks stored", cfg_.nets, kWifiMaxNetworks);
  out.write(buf);
  for (int i = 0; i < cfg_.nets; ++i) {
    std::snprintf(buf, sizeof(buf), "%s\"%s\"", i == 0 ? ": " : ", ", cfg_.ssid[i]);
    out.write(buf);
  }
  if (wifiUp_) std::snprintf(buf, sizeof(buf), " | connected to \"%s\" (%s)\n", wifiSsid_, wifiIp_);
  else std::snprintf(buf, sizeof(buf), " | not connected (only while a cover is needed)\n");
  out.write(buf);
}

// ------------------------------------------------------------ task

void Esp32CoverService::taskEntry(void* self) {
  static_cast<Esp32CoverService*>(self)->taskLoop();
}

void Esp32CoverService::taskLoop() {
  vTaskDelay(pdMS_TO_TICKS(startDelayMs_));
  uint32_t seenVersion = UINT32_MAX;
  for (;;) {
    const uint32_t now = millis();
    uint32_t key;
    char title[96], artist[80];
    bool cfgChanged = false;
    {
      Lock l(mtx_);
      if (cfgVersion_ != seenVersion) {
        seenVersion = cfgVersion_;
        taskCfg_ = cfg_;
        cfgChanged = true;
      }
      key = wantKey_;
      std::snprintf(title, sizeof(title), "%s", wantTitle_);
      std::snprintf(artist, sizeof(artist), "%s", wantArtist_);
    }
    if (cfgChanged) {
      if (agent_.wifiUp()) disconnectWifi();
      access_[0] = '\0';
      lastGoodNet_ = 0;
      agent_.setConfigured(configured(taskCfg_), now);
    }
    agent_.setWanted(key, title, artist, now);
    if (agent_.wifiUp() && WiFi.status() != WL_CONNECTED) {
      agent_.onDisconnected(now);
      Lock l(mtx_);
      wifiUp_ = false;
    }

    const CoverStep step = agent_.next(now);
    switch (step) {
      case CoverStep::None:
        break;
      case CoverStep::ConnectWifi:
        agent_.onWifi(connectWifi(), millis());
        break;
      case CoverStep::DisconnectWifi:
        disconnectWifi();
        agent_.onDisconnected(millis());
        break;
      case CoverStep::RefreshToken: {
        bool rejected = false;
        uint32_t exp = 0;
        const bool ok = refreshToken(rejected, exp);
        agent_.onToken(ok, exp, rejected, millis());
        break;
      }
      case CoverStep::QueryPlaying: {
        uint32_t retry = 0;
        const PlayingResult r = queryPlaying(retry);
        agent_.onPlaying(r, retry, millis());
        break;
      }
      case CoverStep::FetchImage:
        agent_.onImage(fetchImage(), millis());
        break;
    }
    {
      Lock l(mtx_);
      status_ = agent_.status(millis());
      fetchingKey_ = agent_.fetchingKey();
      delivered_ = agent_.delivered();
      gaveUp_ = agent_.gaveUp();
    }
    vTaskDelay(pdMS_TO_TICKS(step == CoverStep::None ? 200 : 20));
  }
}

bool Esp32CoverService::connectWifi() {
  if (taskCfg_.nets <= 0) return false;
  WiFi.persistent(false);  // the networks live in our own NVS keys
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(true);     // modem sleep: required next to Bluetooth
  WiFi.setAutoReconnect(false);
  for (int k = 0; k < taskCfg_.nets; ++k) {
    const int i = (lastGoodNet_ + k) % taskCfg_.nets;
    WiFi.begin(taskCfg_.ssid[i], taskCfg_.pass[i][0] ? taskCfg_.pass[i] : nullptr);
    const uint32_t t0 = millis();
    while (millis() - t0 < kWifiConnectMs) {
      const wl_status_t s = WiFi.status();
      if (s == WL_CONNECTED) {
        lastGoodNet_ = i;
        Lock l(mtx_);
        wifiUp_ = true;
        std::snprintf(wifiSsid_, sizeof(wifiSsid_), "%s", taskCfg_.ssid[i]);
        std::snprintf(wifiIp_, sizeof(wifiIp_), "%s", WiFi.localIP().toString().c_str());
        return true;
      }
      if (s == WL_CONNECT_FAILED) break;
      vTaskDelay(pdMS_TO_TICKS(100));
    }
    WiFi.disconnect(false, false);
    vTaskDelay(pdMS_TO_TICKS(200));
  }
  WiFi.disconnect(true, false);
  WiFi.mode(WIFI_OFF);
  Lock l(mtx_);
  wifiUp_ = false;
  std::snprintf(lastError_, sizeof(lastError_), "no stored Wi-Fi network reachable");
  return false;
}

void Esp32CoverService::disconnectWifi() {
  WiFi.disconnect(true, false);
  WiFi.mode(WIFI_OFF);
  Lock l(mtx_);
  wifiUp_ = false;
}

int Esp32CoverService::request(const char* url, const char* auth, const char* form, uint8_t* buf, size_t cap,
                               size_t& len, uint32_t* retryAfter) {
  len = 0;
  NetworkClientSecure client;
  client.useBuiltinCACertBundle();  // verify the server certificate
  HTTPClient http;
  http.setReuse(false);
  http.setConnectTimeout(kHttpTimeoutMs);
  http.setTimeout(kHttpTimeoutMs);
  if (!http.begin(client, url)) return -1;
  const char* headers[] = {"Retry-After"};
  http.collectHeaders(headers, 1);
  if (auth) http.addHeader("Authorization", auth);
  int code;
  if (form) {
    http.addHeader("Content-Type", "application/x-www-form-urlencoded");
    code = http.POST(reinterpret_cast<uint8_t*>(const_cast<char*>(form)), std::strlen(form));
  } else {
    code = http.GET();
  }
  if (code > 0) {
    if (retryAfter) *retryAfter = static_cast<uint32_t>(http.header("Retry-After").toInt());
    if (code != 204) {
      BufSink sink(buf, cap - 1);
      const int w = http.writeToStream(&sink);
      len = sink.length();
      if (w < 0 || sink.overflow()) code = -2;
    }
    buf[len] = 0;
  }
  http.end();
  return code;
}

bool Esp32CoverService::refreshToken(bool& loginRejected, uint32_t& expiresIn) {
  loginRejected = false;
  char form[700];
  char* w = form;
  const char* end = form + sizeof(form);
  std::snprintf(form, sizeof(form), "grant_type=refresh_token&refresh_token=");
  w = form + std::strlen(form);
  urlEncode(taskCfg_.refresh, w, end);
  std::snprintf(w, static_cast<size_t>(end - w), "&client_id=");
  w += std::strlen(w);
  urlEncode(taskCfg_.client, w, end);

  size_t len = 0;
  const int code = request(kTokenUrl, nullptr, form, body_, kBodyCap, len, nullptr);
  if (code == 200) {
    static SpotifyToken tok;  // 800 bytes: off the task stack
    if (!parseSpotifyToken(reinterpret_cast<const char*>(body_), len, tok)) return false;
    std::snprintf(access_, sizeof(access_), "Bearer %s", tok.access);
    expiresIn = tok.expiresInSec;
    if (tok.refresh[0] && std::strcmp(tok.refresh, taskCfg_.refresh) != 0) {
      std::snprintf(taskCfg_.refresh, sizeof(taskCfg_.refresh), "%s", tok.refresh);
      Lock l(mtx_);
      std::snprintf(cfg_.refresh, sizeof(cfg_.refresh), "%s", tok.refresh);
      refreshChanged_ = true;  // saved to NVS by the main loop
    }
    return true;
  }
  char e[48] = {};
  if (len) parseSpotifyError(reinterpret_cast<const char*>(body_), len, e, sizeof(e));
  // invalid_grant: refresh token revoked or expired; invalid_client: wrong id.
  loginRejected = code == 400 && (std::strcmp(e, "invalid_grant") == 0 || std::strcmp(e, "invalid_client") == 0);
  Lock l(mtx_);
  std::snprintf(lastError_, sizeof(lastError_), "token HTTP %d %s", code, e);
  return false;
}

PlayingResult Esp32CoverService::queryPlaying(uint32_t& retryAfter) {
  size_t len = 0;
  const int code = request(kPlayingUrl, access_, nullptr, body_, kBodyCap, len, &retryAfter);
  if (code == 204) return PlayingResult::Nothing;
  if (code == 401) return PlayingResult::AuthError;
  if (code == 429) return PlayingResult::RateLimited;
  if (code != 200) {
    Lock l(mtx_);
    std::snprintf(lastError_, sizeof(lastError_), "currently-playing HTTP %d", code);
    return PlayingResult::Error;
  }
  static SpotifyTrack t;  // off the task stack
  if (!parseSpotifyPlaying(reinterpret_cast<const char*>(body_), len, t)) return PlayingResult::Nothing;
  if (!spotifyMatches(t, agent_.wantedTitle(), agent_.wantedArtist())) return PlayingResult::NoMatch;
  if (!t.imageUrl[0]) return PlayingResult::NoImage;
  std::snprintf(imageUrl_, sizeof(imageUrl_), "%s", t.imageUrl);
  return PlayingResult::Match;
}

bool Esp32CoverService::fetchImage() {
  if (std::strncmp(imageUrl_, "https://", 8) != 0) return false;
  size_t len = 0;
  const int code = request(imageUrl_, nullptr, nullptr, jpeg_, kJpegCap, len, nullptr);
  if (code != 200 || len < 64) {
    Lock l(mtx_);
    std::snprintf(lastError_, sizeof(lastError_), "cover download HTTP %d", code);
    return false;
  }
  {
    // The main loop has not taken the previous cover yet: wait briefly.
    for (int i = 0; i < 50; ++i) {
      {
        Lock l(mtx_);
        if (!coverReady_) break;
      }
      vTaskDelay(pdMS_TO_TICKS(20));
    }
    Lock l(mtx_);
    if (coverReady_) return false;
  }
  // coverPx_ is not read by the main loop while coverReady_ is false.
  if (!decodeCover(jpeg_, len, coverPx_)) {
    Lock l(mtx_);
    std::snprintf(lastError_, sizeof(lastError_), "cover is not a baseline JPEG");
    return false;
  }
  Lock l(mtx_);
  coverKey_ = agent_.wantedKey();
  coverReady_ = true;
  lastError_[0] = '\0';
  return true;
}

}  // namespace re
