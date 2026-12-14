#include "SimMediaSource.h"

#include <cstdio>
#include <cstring>

namespace re {

namespace {

struct SimTrack {
  const char* title;
  const char* artist;
  const char* album;
  float duration;
};

// Test data only (marked "Simulation" on screen). Covers the cases the UI
// must handle: normal, very long German names, missing artist, no metadata.
const SimTrack kTracks[] = {
    {"Testtitel Eins", "Demo-Interpret", "Simulationsalbum", 187.0f},
    {"Ein ganz besonders langer Testtitel für den runden Bildschirm",
     "Interpretin mit überlangem Namen und Begleitorchester", "Testalbum", 241.0f},
    {"Titel ohne Interpret", "", "", 95.0f},
    {"", "", "", -1.0f},  // player active, but no metadata sent
};
constexpr int kTrackCount = static_cast<int>(sizeof(kTracks) / sizeof(kTracks[0]));

void copyStr(char* dst, size_t cap, const char* src) {
  std::snprintf(dst, cap, "%s", src);
}

}  // namespace

int SimMediaSource::trackCount() { return kTrackCount; }

SimMediaSource::SimMediaSource() {
  s_.supportedCommands = (1u << 0) | (1u << 1) | (1u << 2) | (1u << 3) | (1u << 4);
  load(0, 0);
  s_.playback = PlaybackState::Paused;
  s_.rate = 0.0f;
}

void SimMediaSource::load(int index, uint32_t nowMs) {
  track_ = (index % kTrackCount + kTrackCount) % kTrackCount;
  const SimTrack& t = kTracks[track_];
  s_.status = connected_ ? MediaSourceStatus::Simulated : MediaSourceStatus::Unavailable;
  copyStr(s_.player, sizeof(s_.player), "Simulation");
  copyStr(s_.title, sizeof(s_.title), t.title);
  copyStr(s_.artist, sizeof(s_.artist), t.artist);
  copyStr(s_.album, sizeof(s_.album), t.album);
  s_.hasTrack = t.title[0] != '\0' || t.artist[0] != '\0';
  s_.durationSec = t.duration;
  s_.elapsedSec = t.duration > 0.0f ? 0.0f : -1.0f;
  s_.receivedAtMs = nowMs;
  ++version_;
}

void SimMediaSource::snapshot(MediaState& out) const {
  if (!connected_) {
    out = MediaState{};
    out.status = MediaSourceStatus::Unavailable;
    return;
  }
  out = s_;
}

bool SimMediaSource::send(MediaCommand cmd) {
  if (!connected_) return false;
  const float elapsed = s_.elapsedAt(nowMs_);
  switch (cmd) {
    case MediaCommand::Play:
    case MediaCommand::Pause:
    case MediaCommand::TogglePlayPause: {
      const bool play = cmd == MediaCommand::Play || (cmd == MediaCommand::TogglePlayPause && !s_.isPlaying());
      s_.playback = play ? PlaybackState::Playing : PlaybackState::Paused;
      s_.rate = play ? 1.0f : 0.0f;
      if (elapsed >= 0.0f) s_.elapsedSec = elapsed;
      s_.receivedAtMs = nowMs_;
      ++version_;
      return true;
    }
    case MediaCommand::NextTrack: {
      const PlaybackState keep = s_.playback;
      const float rate = s_.rate;
      load(track_ + 1, nowMs_);
      s_.playback = keep;
      s_.rate = rate;
      return true;
    }
    case MediaCommand::PreviousTrack: {
      const PlaybackState keep = s_.playback;
      const float rate = s_.rate;
      // Like real players: restart the track unless it just began.
      if (elapsed > 3.0f) load(track_, nowMs_);
      else load(track_ - 1, nowMs_);
      s_.playback = keep;
      s_.rate = rate;
      return true;
    }
  }
  return false;
}

void SimMediaSource::update(uint32_t nowMs) {
  nowMs_ = nowMs;
  if (!connected_ || !s_.isPlaying() || s_.durationSec <= 0.0f) return;
  if (s_.elapsedAt(nowMs) >= s_.durationSec) {
    load(track_ + 1, nowMs);
    s_.playback = PlaybackState::Playing;
    s_.rate = 1.0f;
  }
}

void SimMediaSource::setConnected(bool on) {
  if (connected_ == on) return;
  connected_ = on;
  s_.status = on ? MediaSourceStatus::Simulated : MediaSourceStatus::Unavailable;
  if (!on) {
    s_.playback = PlaybackState::Paused;
    s_.rate = 0.0f;
  }
  ++version_;
}

void SimMediaSource::nextVariant() {
  const PlaybackState keep = s_.playback;
  const float rate = s_.rate;
  load(track_ + 1, nowMs_);
  s_.playback = keep;
  s_.rate = rate;
}

}  // namespace re
