#include "Media.h"

#include <cstdlib>

namespace re {

const char* playbackStateName(PlaybackState s) {
  switch (s) {
    case PlaybackState::Paused: return "paused";
    case PlaybackState::Playing: return "playing";
    case PlaybackState::Rewinding: return "rewinding";
    case PlaybackState::FastForwarding: return "fast-forwarding";
    default: return "unknown";
  }
}

const char* mediaSourceStatusName(MediaSourceStatus s) {
  switch (s) {
    case MediaSourceStatus::Searching: return "searching";
    case MediaSourceStatus::NotOffered: return "not-offered";
    case MediaSourceStatus::Ready: return "ready";
    case MediaSourceStatus::Simulated: return "simulated";
    default: return "unavailable";
  }
}

bool parsePlaybackInfo(const char* text, PlaybackState& state, float& rate, float& elapsed) {
  if (!text || !*text) return false;
  char* end = nullptr;
  const long st = std::strtol(text, &end, 10);
  if (end == text || *end != ',') return false;
  const char* p = end + 1;
  const float r = std::strtof(p, &end);
  if (end == p || *end != ',') return false;
  p = end + 1;
  const float e = std::strtof(p, &end);
  if (end == p) return false;
  switch (st) {
    case 0: state = PlaybackState::Paused; break;
    case 1: state = PlaybackState::Playing; break;
    case 2: state = PlaybackState::Rewinding; break;
    case 3: state = PlaybackState::FastForwarding; break;
    default: state = PlaybackState::Unknown; break;
  }
  rate = r;
  elapsed = e;
  return true;
}

}  // namespace re
