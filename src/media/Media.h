// What the robot knows about the music playing on the phone, and how it
// asks the phone to play, pause or skip (MEDIA_INTEGRATION.md).
//
// The ESP32 gets this from the iPhone's Apple Media Service (AMS) over the
// Bluetooth link that the web app opened (AmsClient). AMS has no album art,
// so the robot never shows any. The emulator uses SimMediaSource instead,
// whose data is always marked as simulated. Nothing here is ever invented:
// an empty field means the phone did not send it.
#pragma once

#include <cstdint>

namespace re {

enum class PlaybackState : uint8_t { Unknown = 0, Paused, Playing, Rewinding, FastForwarding };

// AMS remote command ids (Apple Media Service, Table A-1).
enum class MediaCommand : uint8_t {
  Play = 0,
  Pause = 1,
  TogglePlayPause = 2,
  NextTrack = 3,
  PreviousTrack = 4,
};

// Where the media information comes from.
enum class MediaSourceStatus : uint8_t {
  Unavailable = 0,  // no phone link, or the link is not encrypted yet
  Searching,        // looking for the phone's media service
  NotOffered,       // the phone does not offer a media service on this link
  Ready,            // subscribed; values arrive when something plays
  Simulated,        // emulator test data, never real phone data
};

struct MediaState {
  MediaSourceStatus status = MediaSourceStatus::Unavailable;
  bool hasTrack = false;  // at least a title or an artist was received
  char player[40] = {};   // name of the app that plays (e.g. the music app)
  char title[96] = {};
  char artist[80] = {};
  char album[80] = {};
  PlaybackState playback = PlaybackState::Unknown;
  float rate = 0.0f;
  float elapsedSec = -1.0f;   // at receivedAtMs; < 0 = unknown
  float durationSec = -1.0f;  // < 0 = unknown
  uint32_t receivedAtMs = 0;  // when elapsedSec was received
  // Bit n set = MediaCommand n is supported (from the phone; 0 = unknown).
  uint32_t supportedCommands = 0;

  // Elapsed time now, extrapolated like AMS describes (elapsed + dt * rate).
  float elapsedAt(uint32_t nowMs) const {
    if (elapsedSec < 0.0f) return -1.0f;
    float e = elapsedSec + static_cast<float>(nowMs - receivedAtMs) / 1000.0f * rate;
    if (durationSec > 0.0f && e > durationSec) e = durationSec;
    return e < 0.0f ? 0.0f : e;
  }
  bool supports(MediaCommand c) const {
    return supportedCommands == 0 || (supportedCommands & (1u << static_cast<uint8_t>(c))) != 0;
  }
  bool isPlaying() const { return playback == PlaybackState::Playing || playback == PlaybackState::FastForwarding; }
};

class IMediaSource {
 public:
  virtual ~IMediaSource() = default;
  // Copies the current state (thread-safe; the ESP32 fills it from the BLE task).
  virtual void snapshot(MediaState& out) const = 0;
  // Increments on every change (cheap check whether to redraw).
  virtual uint32_t version() const = 0;
  // Sends a command to the phone. False if it cannot be sent now. A sent
  // command only means the phone received it, not that the player obeyed.
  virtual bool send(MediaCommand cmd) = 0;
};

const char* playbackStateName(PlaybackState s);
const char* mediaSourceStatusName(MediaSourceStatus s);
// Parses an AMS PlaybackInfo string "state,rate,elapsed" (false if malformed).
bool parsePlaybackInfo(const char* text, PlaybackState& state, float& rate, float& elapsed);

}  // namespace re
