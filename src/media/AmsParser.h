// Apple Media Service (AMS) message handling that does not depend on the
// Bluetooth stack, so it is tested on the desktop. Formats from Apple's
// "Apple Media Service Reference" (Specification and Appendix).
#pragma once

#include <cstddef>
#include <cstdint>

#include "Media.h"

namespace re {
namespace ams {

// 128-bit UUIDs as strings (service and characteristics).
constexpr const char* kServiceUuid = "89D3502B-0F36-433A-8EF4-C502AD55F8DC";
constexpr const char* kRemoteCommandUuid = "9B3C81D8-57B1-4A8A-B8DF-0E56F7CA51C2";
constexpr const char* kEntityUpdateUuid = "2F7CABCE-808D-411F-9A0C-BB92BA96C102";
constexpr const char* kEntityAttributeUuid = "C6B2F38C-23AB-46D8-A6AB-A3A870BBD5D7";

enum Entity : uint8_t { kPlayer = 0, kQueue = 1, kTrack = 2 };
enum PlayerAttr : uint8_t { kPlayerName = 0, kPlaybackInfo = 1, kVolume = 2 };
enum TrackAttr : uint8_t { kArtist = 0, kAlbum = 1, kTitle = 2, kDuration = 3 };
constexpr uint8_t kFlagTruncated = 0x01;

// Entity Update writes that subscribe to what the robot shows.
// Player: name + playback info. Track: artist, album, title, duration.
extern const uint8_t kSubscribePlayer[3];
extern const uint8_t kSubscribeTrack[5];

// Applies one Entity Update notification (EntityID, AttributeID, Flags,
// UTF-8 value). Returns true if it changed something shown on screen.
// A truncated value is kept as received (it ends cleanly on a UTF-8
// character boundary); the robot does not need the full text.
bool applyEntityUpdate(MediaState& s, const uint8_t* data, size_t len, uint32_t nowMs);

// Remote Command notification: the list of command ids the player supports.
void applySupportedCommands(MediaState& s, const uint8_t* data, size_t len);

}  // namespace ams
}  // namespace re
