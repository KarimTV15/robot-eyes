// Phone music: the AMS message handling (formats from Apple's Apple Media
// Service Reference) and the emulator's simulated source.
#include <cstring>
#include <string>
#include <vector>

#include "media/AmsParser.h"
#include "media/SimMediaSource.h"
#include "test_framework.h"

using namespace re;

namespace {

std::vector<uint8_t> update(uint8_t entity, uint8_t attr, const char* value, uint8_t flags = 0) {
  std::vector<uint8_t> v = {entity, attr, flags};
  v.insert(v.end(), value, value + std::strlen(value));
  return v;
}

bool feed(MediaState& s, const std::vector<uint8_t>& v, uint32_t now = 1000) {
  return ams::applyEntityUpdate(s, v.data(), v.size(), now);
}

}  // namespace

TEST_CASE("unit", ams_playback_info_parsing) {
  PlaybackState st;
  float rate = 0, el = 0;
  CHECK(parsePlaybackInfo("1,1.0,42.5", st, rate, el));
  CHECK(st == PlaybackState::Playing);
  CHECK_NEAR(rate, 1.0f, 1e-6);
  CHECK_NEAR(el, 42.5f, 1e-4);
  CHECK(parsePlaybackInfo("0,0.0,7", st, rate, el));
  CHECK(st == PlaybackState::Paused);
  CHECK(parsePlaybackInfo("3,2.0,1.5", st, rate, el));
  CHECK(st == PlaybackState::FastForwarding);
  CHECK(!parsePlaybackInfo("", st, rate, el));
  CHECK(!parsePlaybackInfo("1,1.0", st, rate, el));
  CHECK(!parsePlaybackInfo("x,1,2", st, rate, el));
  CHECK(!parsePlaybackInfo("1;1;2", st, rate, el));
}

TEST_CASE("unit", ams_entity_updates_fill_the_state) {
  MediaState s;
  CHECK(feed(s, update(ams::kTrack, ams::kTitle, "Testtitel")));
  CHECK(std::string(s.title) == "Testtitel");
  CHECK(s.hasTrack);
  CHECK(!feed(s, update(ams::kTrack, ams::kTitle, "Testtitel")));  // unchanged
  CHECK(feed(s, update(ams::kTrack, ams::kArtist, "Interpretin \xC3\xBC")));
  CHECK(std::string(s.artist) == "Interpretin \xC3\xBC");
  CHECK(feed(s, update(ams::kTrack, ams::kAlbum, "Album")));
  CHECK(feed(s, update(ams::kTrack, ams::kDuration, "187.25")));
  CHECK_NEAR(s.durationSec, 187.25f, 1e-3);
  CHECK(feed(s, update(ams::kPlayer, ams::kPlayerName, "Musik")));
  CHECK(std::string(s.player) == "Musik");
  CHECK(feed(s, update(ams::kPlayer, ams::kPlaybackInfo, "1,1.0,10.0"), 5000));
  CHECK(s.isPlaying());
  CHECK(s.receivedAtMs == 5000);
  // elapsed = elapsed + (now - received) * rate
  CHECK_NEAR(s.elapsedAt(8000), 13.0f, 1e-3);
  // never beyond the duration
  CHECK_NEAR(s.elapsedAt(5000 + 1000000), 187.25f, 1e-3);
  // paused: rate 0, time stands still
  CHECK(feed(s, update(ams::kPlayer, ams::kPlaybackInfo, "0,0.0,20.0"), 9000));
  CHECK(!s.isPlaying());
  CHECK_NEAR(s.elapsedAt(20000), 20.0f, 1e-3);
  // empty playback info: no player
  CHECK(feed(s, update(ams::kPlayer, ams::kPlaybackInfo, "")));
  CHECK(s.playback == PlaybackState::Unknown);
  CHECK(s.elapsedAt(1) < 0.0f);
  // bad duration: unknown
  CHECK(feed(s, update(ams::kTrack, ams::kDuration, "abc")));
  CHECK(s.durationSec < 0.0f);
  // clearing title and artist: no track
  feed(s, update(ams::kTrack, ams::kTitle, ""));
  feed(s, update(ams::kTrack, ams::kArtist, ""));
  CHECK(!s.hasTrack);
}

TEST_CASE("unit", ams_rejects_short_and_cuts_utf8_cleanly) {
  MediaState s;
  const uint8_t tooShort[2] = {ams::kTrack, ams::kTitle};
  CHECK(!ams::applyEntityUpdate(s, tooShort, 2, 0));
  CHECK(!ams::applyEntityUpdate(s, nullptr, 0, 0));
  // AMS truncated the value in the middle of "ü" (0xC3 0xBC): drop the half.
  std::vector<uint8_t> v = {ams::kTrack, ams::kTitle, ams::kFlagTruncated, 'G', 'r', 0xC3};
  CHECK(ams::applyEntityUpdate(s, v.data(), v.size(), 0));
  CHECK(std::string(s.title) == "Gr");
  // A value longer than the buffer is cut on a character boundary.
  std::string longTitle;
  for (int i = 0; i < 60; ++i) longTitle += "\xC3\xA4";  // 120 bytes of "ä"
  CHECK(feed(s, update(ams::kTrack, ams::kTitle, longTitle.c_str())));
  const size_t n = std::strlen(s.title);
  CHECK(n < sizeof(s.title));
  CHECK(n % 2 == 0);  // whole two-byte characters only
  // Unknown entity / attribute: ignored.
  CHECK(!feed(s, update(7, 0, "x")));
  CHECK(!feed(s, update(ams::kTrack, 9, "x")));
}

TEST_CASE("unit", ams_supported_commands) {
  MediaState s;
  CHECK(s.supports(MediaCommand::NextTrack));  // unknown list: allow
  const uint8_t cmds[] = {0, 1, 3};             // play, pause, next
  ams::applySupportedCommands(s, cmds, sizeof(cmds));
  CHECK(s.supports(MediaCommand::Play));
  CHECK(s.supports(MediaCommand::TogglePlayPause));  // derived from play/pause
  CHECK(s.supports(MediaCommand::NextTrack));
  CHECK(!s.supports(MediaCommand::PreviousTrack));
}

TEST_CASE("unit", sim_media_is_labelled_and_controllable) {
  SimMediaSource sim;
  MediaState s;
  sim.snapshot(s);
  CHECK(s.status == MediaSourceStatus::Simulated);  // never looks like phone data
  CHECK(std::string(s.player) == "Simulation");
  CHECK(!s.isPlaying());
  const uint32_t v0 = sim.version();
  sim.update(1000);
  CHECK(sim.send(MediaCommand::TogglePlayPause));
  CHECK(sim.version() != v0);
  sim.snapshot(s);
  CHECK(s.isPlaying());
  sim.update(6000);
  sim.snapshot(s);
  CHECK_NEAR(s.elapsedAt(6000), 5.0f, 0.01f);
  // previous after 5 s restarts the track
  const int track = sim.trackIndex();
  CHECK(sim.send(MediaCommand::PreviousTrack));
  CHECK(sim.trackIndex() == track);
  sim.snapshot(s);
  CHECK_NEAR(s.elapsedAt(6000), 0.0f, 0.01f);
  CHECK(sim.send(MediaCommand::NextTrack));
  CHECK(sim.trackIndex() == (track + 1) % SimMediaSource::trackCount());
  sim.snapshot(s);
  CHECK(s.isPlaying());  // keeps playing across tracks
  // previous right at the start goes back a track
  CHECK(sim.send(MediaCommand::PreviousTrack));
  CHECK(sim.trackIndex() == track);
  // switched off: no data, commands refused
  sim.setConnected(false);
  sim.snapshot(s);
  CHECK(s.status == MediaSourceStatus::Unavailable);
  CHECK(!s.hasTrack);
  CHECK(!sim.send(MediaCommand::TogglePlayPause));
  // the variant with no metadata
  sim.setConnected(true);
  for (int i = 0; i < SimMediaSource::trackCount(); ++i) {
    sim.nextVariant();
    sim.snapshot(s);
    if (!s.hasTrack) break;
  }
  CHECK(!s.hasTrack);
  CHECK(s.durationSec < 0.0f);
}

TEST_CASE("unit", sim_media_advances_at_track_end) {
  SimMediaSource sim;
  sim.update(0);
  sim.send(MediaCommand::Play);
  const int track = sim.trackIndex();
  MediaState s;
  sim.snapshot(s);
  sim.update(static_cast<uint32_t>(s.durationSec * 1000.0f) + 50);
  CHECK(sim.trackIndex() == (track + 1) % SimMediaSource::trackCount());
}
