// Album covers on the robot (MEDIA_INTEGRATION.md, BLE_PROTOCOL.md 14).
// AMS gives no artwork, so the phone app looks the cover up, scales it to
// kArtSize x kArtSize RGB565 and sends it over the custom service, or the
// robot fetches it from Spotify over Wi-Fi (SpotifyCover.h). This
// keeps the last few covers (by track key) and says what the music screen
// shows. Pure logic, no platform code; memory comes from the caller (PSRAM
// on the ESP32). No heap allocation.
#pragma once

#include <cstddef>
#include <cstdint>

#include "Media.h"
#include "protocol_config.h"

namespace re {

constexpr int kArtPixels = proto::kArtSize * proto::kArtSize;
constexpr int kArtSlots = 4;
constexpr uint32_t kArtLoadingTimeoutMs = 20000;  // then "Cover nicht verfügbar"

// Key of a cover: FNV-1a over lower-cased artist + album (title if no album).
// 0 = nothing playing. Same function in the web app (artwork.ts).
uint32_t artworkKey(const char* artist, const char* album, const char* title);
void artworkKeyText(uint32_t key, char out[9]);
bool parseArtworkKey(const char* text, size_t n, uint32_t& key);

enum class ArtView : uint8_t {
  NoTrack = 0,  // nothing playing: no cover area text
  Loading,      // the phone app is looking for it
  Ready,        // pixels available
  Unavailable,  // no app connected, app found none, lookup off or failed
};
const char* artViewName(ArtView v);

struct ArtworkSlot {
  uint32_t key = 0;
  bool none = false;  // the phone answered "no cover"
  uint8_t reason = 0;
  uint32_t usedAt = 0;
  uint16_t px[kArtPixels];  // native RGB565, row-major
};

struct ArtworkMemory {
  ArtworkSlot slots[kArtSlots];
};

enum class ArtAccept : uint8_t { Stored, StoredNotCurrent, NoneStored, Invalid };

class ArtworkStore {
 public:
  explicit ArtworkStore(ArtworkMemory& mem) : m_(mem) {}

  // The track changed (key 0 = nothing playing). Returns true if the robot
  // has no cover for it yet (the phone should send one).
  bool setCurrent(uint32_t key, uint32_t nowMs);
  uint32_t currentKey() const { return current_; }
  bool needsCover() const;

  // Whether a phone app that can send covers is connected.
  void setPeerCanSend(bool can, uint32_t nowMs);
  bool peerCanSend() const { return peer_; }

  // The robot fetches covers itself (Spotify over Wi-Fi, SpotifyCover.h):
  // while it works on the current track the music screen shows "loading".
  void setLocalFetch(bool active, uint32_t nowMs);
  bool localFetch() const { return local_; }
  // A cover the robot fetched itself (kArtPixels native RGB565 values).
  ArtAccept storePixels(uint32_t key, const uint16_t* px, uint32_t nowMs);

  // A binary RART message from the phone. Validated completely before
  // anything is stored; an older track's cover is kept in the cache.
  ArtAccept accept(const uint8_t* msg, size_t len, uint32_t nowMs);

  ArtView view(uint32_t nowMs) const;
  const uint16_t* currentPixels() const;  // nullptr unless view() == Ready
  uint32_t version() const { return version_; }
  uint32_t received() const { return received_; }
  uint32_t rejected() const { return rejected_; }

  static bool isArtworkMessage(const uint8_t* msg, size_t len);

 private:
  int find(uint32_t key) const;
  int victim() const;

  ArtworkMemory& m_;
  uint32_t current_ = 0;
  uint32_t currentSince_ = 0;
  bool peer_ = false;
  uint32_t peerSince_ = 0;
  bool local_ = false;
  uint32_t version_ = 1;
  uint32_t received_ = 0;
  uint32_t rejected_ = 0;
};

}  // namespace re
