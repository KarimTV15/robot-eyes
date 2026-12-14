#include "AmsParser.h"

#include <cstdlib>
#include <cstring>

namespace re {
namespace ams {

const uint8_t kSubscribePlayer[3] = {kPlayer, kPlayerName, kPlaybackInfo};
const uint8_t kSubscribeTrack[5] = {kTrack, kArtist, kAlbum, kTitle, kDuration};

namespace {

// Copies a UTF-8 value into a fixed buffer without splitting a character.
void copyValue(char* dst, size_t cap, const uint8_t* src, size_t len) {
  if (cap == 0) return;
  size_t n = len < cap - 1 ? len : cap - 1;
  // Drop a trailing incomplete character (our cut or AMS truncation).
  size_t lead = n;
  while (lead > 0 && (src[lead - 1] & 0xC0u) == 0x80u) --lead;
  if (lead > 0) {
    const uint8_t b = src[lead - 1];
    const size_t need = b >= 0xF0u ? 4 : b >= 0xE0u ? 3 : b >= 0xC0u ? 2 : 1;
    if (n - (lead - 1) < need) n = lead - 1;
  }
  std::memcpy(dst, src, n);
  dst[n] = '\0';
}

bool setText(char* field, size_t cap, const uint8_t* v, size_t len) {
  char tmp[128];
  copyValue(tmp, cap < sizeof(tmp) ? cap : sizeof(tmp), v, len);
  if (std::strcmp(tmp, field) == 0) return false;
  std::strcpy(field, tmp);
  return true;
}

}  // namespace

bool applyEntityUpdate(MediaState& s, const uint8_t* data, size_t len, uint32_t nowMs) {
  if (!data || len < 3) return false;
  const uint8_t entity = data[0], attr = data[1];
  const uint8_t* v = data + 3;
  const size_t vlen = len - 3;
  bool changed = false;
  if (entity == kPlayer) {
    if (attr == kPlayerName) {
      changed = setText(s.player, sizeof(s.player), v, vlen);
    } else if (attr == kPlaybackInfo) {
      char buf[64];
      copyValue(buf, sizeof(buf), v, vlen);
      PlaybackState st;
      float rate, elapsed;
      if (parsePlaybackInfo(buf, st, rate, elapsed)) {
        s.playback = st;
        s.rate = rate;
        s.elapsedSec = elapsed;
        s.receivedAtMs = nowMs;
        changed = true;  // the progress bar restarts from the new value
      } else if (vlen == 0) {
        // Empty value: nothing is playing / no player.
        changed = s.playback != PlaybackState::Unknown;
        s.playback = PlaybackState::Unknown;
        s.rate = 0.0f;
        s.elapsedSec = -1.0f;
      }
    }
  } else if (entity == kTrack) {
    switch (attr) {
      case kArtist: changed = setText(s.artist, sizeof(s.artist), v, vlen); break;
      case kAlbum: changed = setText(s.album, sizeof(s.album), v, vlen); break;
      case kTitle: changed = setText(s.title, sizeof(s.title), v, vlen); break;
      case kDuration: {
        char buf[32];
        copyValue(buf, sizeof(buf), v, vlen);
        char* end = nullptr;
        const float d = std::strtof(buf, &end);
        const float nd = (end != buf && d > 0.0f) ? d : -1.0f;
        changed = nd != s.durationSec;
        s.durationSec = nd;
        break;
      }
      default: break;
    }
    s.hasTrack = s.title[0] != '\0' || s.artist[0] != '\0';
  }
  return changed;
}

void applySupportedCommands(MediaState& s, const uint8_t* data, size_t len) {
  uint32_t mask = 0;
  for (size_t i = 0; i < len; ++i)
    if (data[i] < 32) mask |= 1u << data[i];
  // TogglePlayPause is what the robot sends; derive it from Play/Pause too.
  if (mask & ((1u << 0) | (1u << 1))) mask |= 1u << 2;
  s.supportedCommands = mask;
}

}  // namespace ams
}  // namespace re
