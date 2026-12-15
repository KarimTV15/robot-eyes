// Spotify cover fetcher: parsing, matching, scaling, scheduler, commands
// (SPOTIFY_COVER.md). The ESP32 network task only executes the steps the
// CoverAgent decides; everything here runs without a network.
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "media/Artwork.h"
#include "media/SpotifyCover.h"
#include "support/SimHarness.h"
#include "test_framework.h"

using namespace re;

namespace {

// Shape of GET /v1/me/player/currently-playing (Spotify Web API reference).
const char* kTrackJson = R"js({
  "timestamp": 1797326910812, "progress_ms": 42000, "is_playing": true,
  "currently_playing_type": "track",
  "item": {
    "type": "track", "id": "4uLU6hMCjMI75M1A2tKUQC", "name": "Bohemian Rhapsody - Remastered 2011",
    "duration_ms": 354320, "explicit": false,
    "artists": [ { "name": "Queen", "id": "1dfeR4HaWDbWqFHLkxsg1d" }, { "name": "Somebody" } ],
    "album": {
      "name": "A Night At The Opera (2011 Remaster)", "album_type": "album",
      "images": [
        { "url": "https://i.scdn.co/image/large640", "height": 640, "width": 640 },
        { "url": "https://i.scdn.co/image/medium300", "height": 300, "width": 300 },
        { "url": "https://i.scdn.co/image/small64", "height": 64, "width": 64 }
      ]
    }
  }
})js";

const char* kEpisodeJson = R"js({"is_playing":false,"currently_playing_type":"episode",
  "item":{"type":"episode","name":"Folge 12: Roboter überall","images":[{"url":"https://i.scdn.co/image/ep300","width":300,"height":300}],
  "show":{"name":"Technik-Talk","images":[{"url":"https://i.scdn.co/image/show640","width":640,"height":640}]}}})js";

const char* kAdJson = R"js({"is_playing":true,"currently_playing_type":"ad","item":null})js";

bool parse(const char* json, SpotifyTrack& t) { return parseSpotifyPlaying(json, std::strlen(json), t); }

// Runs the agent like the ESP32 task does, with scripted results.
struct Script {
  CoverAgent a;
  uint32_t now = 1000;
  std::vector<CoverStep> steps;

  CoverStep step() {
    const CoverStep s = a.next(now);
    if (s != CoverStep::None) steps.push_back(s);
    return s;
  }
  void advance(uint32_t ms) { now += ms; }
};

}  // namespace

// ---------------------------------------------------------------- parsing

TEST_CASE("unit", spotify_parse_track_picks_300px_cover) {
  SpotifyTrack t;
  REQUIRE(parse(kTrackJson, t));
  CHECK(t.isPlaying);
  CHECK(std::strcmp(t.type, "track") == 0);
  CHECK(std::strcmp(t.title, "Bohemian Rhapsody - Remastered 2011") == 0);
  CHECK(std::strcmp(t.artist, "Queen") == 0);  // first artist only
  CHECK(std::strcmp(t.album, "A Night At The Opera (2011 Remaster)") == 0);
  CHECK(std::strcmp(t.imageUrl, "https://i.scdn.co/image/medium300") == 0);
  CHECK(t.imageWidth == 300);
}

TEST_CASE("unit", spotify_parse_episode_and_unicode) {
  SpotifyTrack t;
  REQUIRE(parse(kEpisodeJson, t));
  CHECK(!t.isPlaying);
  CHECK(std::strcmp(t.type, "episode") == 0);
  CHECK(std::strcmp(t.title, "Folge 12: Roboter \xC3\xBC" "berall") == 0);  // ü -> UTF-8
  CHECK(std::strcmp(t.artist, "Technik-Talk") == 0);
  CHECK(std::strcmp(t.imageUrl, "https://i.scdn.co/image/ep300") == 0);
}

TEST_CASE("unit", spotify_parse_rejects_ads_and_garbage) {
  SpotifyTrack t;
  CHECK(!parse(kAdJson, t));
  CHECK(!parse("", t));
  CHECK(!parse("{\"item\":", t));
  CHECK(!parse("[1,2,3]", t));
  CHECK(!parse(R"js({"item":{"type":"track"}})js", t));  // no name
  // Only small images: the biggest one is taken.
  REQUIRE(parse(R"js({"item":{"name":"X","album":{"images":[{"url":"https://a/64","width":64},{"url":"https://a/120","width":120}]}}})js", t));
  CHECK(std::strcmp(t.imageUrl, "https://a/120") == 0);
  // No images at all: parsed, but no URL.
  REQUIRE(parse(R"js({"item":{"name":"X","album":{"images":[]}}})js", t));
  CHECK(t.imageUrl[0] == '\0');
}

TEST_CASE("unit", spotify_parse_token_and_error) {
  SpotifyToken tok;
  const char* a = R"js({"access_token":"BQabc","token_type":"Bearer","expires_in":3600,"refresh_token":"AQnew","scope":"user-read-currently-playing"})js";
  REQUIRE(parseSpotifyToken(a, std::strlen(a), tok));
  CHECK(std::strcmp(tok.access, "BQabc") == 0);
  CHECK(tok.expiresInSec == 3600);
  CHECK(std::strcmp(tok.refresh, "AQnew") == 0);
  const char* b = R"js({"access_token":"BQxyz","token_type":"Bearer","expires_in":3600})js";
  REQUIRE(parseSpotifyToken(b, std::strlen(b), tok));
  CHECK(tok.refresh[0] == '\0');  // keep the old refresh token
  const char* c = R"js({"token_type":"Bearer"})js";
  CHECK(!parseSpotifyToken(c, std::strlen(c), tok));

  char e[48];
  const char* d = R"js({"error":"invalid_grant","error_description":"Refresh token revoked"})js";
  parseSpotifyError(d, std::strlen(d), e, sizeof(e));
  CHECK(std::strcmp(e, "invalid_grant") == 0);
  const char* f = R"js({"error":{"status":401,"message":"The access token expired"}})js";
  parseSpotifyError(f, std::strlen(f), e, sizeof(e));
  CHECK(std::strcmp(e, "The access token expired") == 0);
  parseSpotifyError("nope", 4, e, sizeof(e));
  CHECK(e[0] == '\0');
}

// ---------------------------------------------------------------- matching

TEST_CASE("unit", spotify_match_same_track_only) {
  SpotifyTrack t;
  REQUIRE(parse(kTrackJson, t));
  CHECK(spotifyMatches(t, "Bohemian Rhapsody - Remastered 2011", "Queen"));
  CHECK(spotifyMatches(t, "bohemian rhapsody", "QUEEN"));                 // case, version suffix
  CHECK(spotifyMatches(t, "Bohemian Rhapsody (Remastered 2011)", "Queen, Somebody"));  // AMS lists all
  CHECK(spotifyMatches(t, "Bohemian Rhapsody", ""));                       // no artist from AMS
  CHECK(!spotifyMatches(t, "Under Pressure", "Queen"));                    // other song
  CHECK(!spotifyMatches(t, "Bohemian Rhapsody", "Panic! At The Disco"));   // cover version
  CHECK(!spotifyMatches(t, "", "Queen"));
  CHECK(!spotifyMatches(t, "Bohemian", "Queen"));                          // no prefix matches
  SpotifyTrack u;
  std::snprintf(u.title, sizeof(u.title), "%s", "Über den Wolken");
  std::snprintf(u.artist, sizeof(u.artist), "%s", "Reinhard Mey");
  CHECK(spotifyMatches(u, "Über den Wolken", "Reinhard Mey"));
  CHECK(!spotifyMatches(u, "Unter den Wolken", "Reinhard Mey"));
}

// ---------------------------------------------------------------- scaling

TEST_CASE("unit", spotify_scale_crops_and_averages) {
  // 4x2 image, left half red, right half blue: the centred 2x2 square
  // covers columns 1..2, one red and one blue column.
  const uint8_t rgb[4 * 2 * 3] = {
      255, 0, 0, 255, 0, 0, 0, 0, 255, 0, 0, 255,  //
      255, 0, 0, 255, 0, 0, 0, 0, 255, 0, 0, 255,
  };
  uint16_t out[4];
  scaleCoverRgb888(rgb, 4, 2, out, 2);
  CHECK(out[0] == 0xF800 && out[2] == 0xF800);  // left column red
  CHECK(out[1] == 0x001F && out[3] == 0x001F);  // right column blue
  scaleCoverRgb888(rgb, 4, 2, out, 1);          // one pixel: average of red and blue
  CHECK(out[0] == static_cast<uint16_t>(((128 & 0xF8) << 8) | (128 >> 3)));

  // Solid 300x300 -> 96x96, every pixel the same colour.
  std::vector<uint8_t> big(300 * 300 * 3);
  for (size_t i = 0; i < big.size(); i += 3) {
    big[i] = 30;
    big[i + 1] = 150;
    big[i + 2] = 255;
  }
  std::vector<uint16_t> art(kArtPixels, 0);
  scaleCoverRgb888(big.data(), 300, 300, art.data(), proto::kArtSize);
  const uint16_t want = static_cast<uint16_t>(((30 & 0xF8) << 8) | ((150 & 0xFC) << 3) | (255 >> 3));
  bool all = true;
  for (uint16_t v : art) all = all && v == want;
  CHECK(all);
  // Upscaling (tiny cover) still fills every pixel. The first 12 bytes read
  // as a 2x2 image are a red row and a blue row.
  std::vector<uint16_t> up(16, 0);
  scaleCoverRgb888(rgb, 2, 2, up.data(), 4);
  CHECK(up[0] == 0xF800 && up[7] == 0xF800);
  CHECK(up[8] == 0x001F && up[15] == 0x001F);
}

// ---------------------------------------------------------------- scheduler

TEST_CASE("unit", cover_agent_idle_until_configured_and_needed) {
  Script s;
  CHECK(s.step() == CoverStep::None);  // not set up
  CHECK(s.a.status(s.now) == CoverStatus::NotSetUp);
  s.a.setWanted(0x1234, "Song", "Artist", s.now);
  CHECK(s.step() == CoverStep::None);  // still not set up: never touches Wi-Fi
  s.a.setConfigured(true, s.now);
  CHECK(s.a.status(s.now) == CoverStatus::Working);
  CHECK(s.step() == CoverStep::ConnectWifi);
  s.a.setWanted(0, "", "", s.now);
  CHECK(s.step() == CoverStep::None);  // nothing needed any more
  CHECK(s.a.status(s.now) == CoverStatus::Idle);
}

TEST_CASE("unit", cover_agent_happy_path) {
  Script s;
  s.a.setConfigured(true, s.now);
  s.a.setWanted(0xBEEF, "Song", "Artist", s.now);
  CHECK(s.a.fetchingKey() == 0xBEEFu);
  REQUIRE(s.step() == CoverStep::ConnectWifi);
  s.a.onWifi(true, s.now);
  REQUIRE(s.step() == CoverStep::RefreshToken);
  s.a.onToken(true, 3600, false, s.now);
  REQUIRE(s.step() == CoverStep::QueryPlaying);
  s.a.onPlaying(PlayingResult::Match, 0, s.now);
  REQUIRE(s.step() == CoverStep::FetchImage);
  s.a.onImage(true, s.now);
  CHECK(s.step() == CoverStep::None);
  CHECK(s.a.delivered() == 1u);
  CHECK(s.a.fetchingKey() == 0u);
  // The same key again (cover now in the store -> main loop sends 0) ...
  s.a.setWanted(0, "", "", s.now);
  // ... next track: token still valid, Wi-Fi still up -> straight to the query.
  s.advance(30000);
  s.a.setWanted(0xCAFE, "Next", "Artist", s.now);
  CHECK(s.step() == CoverStep::QueryPlaying);
  // Wi-Fi goes off after 3 minutes without work.
  s.a.onPlaying(PlayingResult::Match, 0, s.now);
  s.a.onImage(true, s.now);
  s.a.setWanted(0, "", "", s.now);
  s.advance(kCoverIdleDisconnectMs - 1);
  CHECK(s.step() == CoverStep::None);
  s.advance(1);
  CHECK(s.step() == CoverStep::DisconnectWifi);
  s.a.onDisconnected(s.now);
  CHECK(s.step() == CoverStep::None);
  CHECK(!s.a.wifiUp());
}

TEST_CASE("unit", cover_agent_retries_mismatch_then_gives_up) {
  Script s;
  s.a.setConfigured(true, s.now);
  s.a.setWanted(7, "Apple Music Song", "Someone", s.now);
  s.a.onWifi(true, s.now);
  s.a.onToken(true, 3600, false, s.now);
  int queries = 0;
  for (int guard = 0; guard < 200 && s.a.fetchingKey() != 0; ++guard) {
    const CoverStep st = s.step();
    if (st == CoverStep::QueryPlaying) {
      ++queries;
      s.a.onPlaying(queries % 2 ? PlayingResult::NoMatch : PlayingResult::Nothing, 0, s.now);
    }
    s.advance(500);
  }
  CHECK(queries == kCoverMaxQueries);
  CHECK(s.a.gaveUp() == 1u);
  CHECK(s.a.fetchingKey() == 0u);
  // Same track again: no new queries (no polling loop).
  s.a.setWanted(7, "Apple Music Song", "Someone", s.now);
  s.advance(60000);
  CHECK(s.step() == CoverStep::None);
  // A matching track found on a retry is fetched.
  s.a.setWanted(8, "Song", "A", s.now);
  CHECK(s.step() == CoverStep::QueryPlaying);
  s.a.onPlaying(PlayingResult::NoMatch, 0, s.now);  // Spotify still on the old track
  CHECK(s.step() == CoverStep::None);
  s.advance(kCoverRetryMs[0]);
  CHECK(s.step() == CoverStep::QueryPlaying);
  s.a.onPlaying(PlayingResult::Match, 0, s.now);
  CHECK(s.step() == CoverStep::FetchImage);
}

TEST_CASE("unit", cover_agent_expired_token_and_401) {
  Script s;
  s.a.setConfigured(true, s.now);
  s.a.setWanted(1, "Song", "A", s.now);
  s.a.onWifi(true, s.now);
  s.a.onToken(true, 3600, false, s.now);
  CHECK(s.a.tokenValid(s.now));
  // One minute before expiry the token is refreshed.
  s.advance(3600u * 1000u - kCoverTokenMarginMs);
  CHECK(!s.a.tokenValid(s.now));
  CHECK(s.step() == CoverStep::RefreshToken);
  s.a.onToken(true, 3600, false, s.now);
  // A 401 gets one immediate refresh ...
  CHECK(s.step() == CoverStep::QueryPlaying);
  s.a.onPlaying(PlayingResult::AuthError, 0, s.now);
  CHECK(s.step() == CoverStep::RefreshToken);
  s.a.onToken(true, 3600, false, s.now);
  // ... a second 401 in a row backs off instead of looping.
  CHECK(s.step() == CoverStep::QueryPlaying);
  s.a.onPlaying(PlayingResult::AuthError, 0, s.now);
  CHECK(s.step() == CoverStep::None);
  CHECK(s.a.status(s.now) == CoverStatus::Error);
  s.advance(kCoverErrorBackoffMinMs);
  CHECK(s.step() == CoverStep::RefreshToken);
}

TEST_CASE("unit", cover_agent_login_rejected_stops) {
  Script s;
  s.a.setConfigured(true, s.now);
  s.a.setWanted(1, "Song", "A", s.now);
  s.a.onWifi(true, s.now);
  s.a.onToken(false, 0, true, s.now);  // invalid_grant
  CHECK(s.a.status(s.now) == CoverStatus::LoginExpired);
  CHECK(s.step() == CoverStep::DisconnectWifi);
  s.a.onDisconnected(s.now);
  s.advance(600000);
  CHECK(s.step() == CoverStep::None);  // never retries a rejected login
  s.a.setConfigured(true, s.now);      // new login from the setup page
  CHECK(s.step() == CoverStep::ConnectWifi);
}

TEST_CASE("unit", cover_agent_wifi_backoff_and_rate_limit) {
  Script s;
  s.a.setConfigured(true, s.now);
  s.a.setWanted(1, "Song", "A", s.now);
  REQUIRE(s.step() == CoverStep::ConnectWifi);
  s.a.onWifi(false, s.now);
  CHECK(s.a.status(s.now) == CoverStatus::NoWifi);
  CHECK(s.step() == CoverStep::None);
  s.advance(kCoverWifiBackoffMinMs - 1);
  CHECK(s.step() == CoverStep::None);
  s.advance(1);
  CHECK(s.step() == CoverStep::ConnectWifi);
  s.a.onWifi(false, s.now);  // second failure: twice the wait
  s.advance(kCoverWifiBackoffMinMs);
  CHECK(s.step() == CoverStep::None);
  s.advance(kCoverWifiBackoffMinMs);
  CHECK(s.step() == CoverStep::ConnectWifi);
  // The backoff never exceeds the maximum.
  for (int i = 0; i < 20; ++i) {
    s.a.onWifi(false, s.now);
    s.advance(kCoverWifiBackoffMaxMs);
    CHECK(s.step() == CoverStep::ConnectWifi);
  }
  s.a.onWifi(true, s.now);
  s.a.onToken(true, 3600, false, s.now);
  REQUIRE(s.step() == CoverStep::QueryPlaying);
  s.a.onPlaying(PlayingResult::RateLimited, 30, s.now);
  CHECK(s.a.status(s.now) == CoverStatus::RateLimited);
  s.advance(29999);
  CHECK(s.step() == CoverStep::None);
  s.advance(1);
  CHECK(s.step() == CoverStep::QueryPlaying);
}

TEST_CASE("unit", cover_agent_image_failure_and_new_track) {
  Script s;
  s.a.setConfigured(true, s.now);
  s.a.setWanted(1, "Song", "A", s.now);
  s.a.onWifi(true, s.now);
  s.a.onToken(true, 3600, false, s.now);
  s.a.onPlaying(PlayingResult::Match, 0, s.now);
  REQUIRE(s.step() == CoverStep::FetchImage);
  s.a.onImage(false, s.now);
  CHECK(s.step() == CoverStep::None);
  s.advance(kCoverErrorBackoffMinMs);
  CHECK(s.step() == CoverStep::FetchImage);
  // The track changes while the image was pending: the old fetch is dropped.
  s.a.setWanted(2, "Other", "B", s.now);
  CHECK(s.step() == CoverStep::QueryPlaying);
  // No cover at Spotify: give up immediately.
  s.a.onPlaying(PlayingResult::NoImage, 0, s.now);
  CHECK(s.a.fetchingKey() == 0u);
  CHECK(s.a.gaveUp() == 1u);
}

// ---------------------------------------------------------------- commands

TEST_CASE("unit", net_commands_parse) {
  NetCommand c;
  char err[128];
  CHECK(isNetCommandLine("wifi"));
  CHECK(isNetCommandLine("  SPOTIFY status"));
  CHECK(!isNetCommandLine("wifis"));
  CHECK(!isNetCommandLine("emo happy"));
  CHECK(!isNetCommandLine(""));

  REQUIRE(parseNetCommand("wifi", c, err, sizeof(err)));
  CHECK(c.type == NetCommandType::WifiStatus);
  REQUIRE(parseNetCommand("WIFI add HomeNet Secret123", c, err, sizeof(err)));
  CHECK(c.type == NetCommandType::WifiAdd);
  CHECK(std::strcmp(c.a, "HomeNet") == 0 && std::strcmp(c.b, "Secret123") == 0);  // case kept
  REQUIRE(parseNetCommand("wifi add Cafe", c, err, sizeof(err)));  // open network
  CHECK(c.b[0] == '\0');
  CHECK(!parseNetCommand("wifi add Home short", c, err, sizeof(err)));  // < 8 characters
  CHECK(std::strstr(err, "8..63") != nullptr);
  CHECK(!parseNetCommand("wifi add My Home Net pass1234", c, err, sizeof(err)));  // spaces: use addhex

  // "iPhone von Karim" / "pässwörd 1" (UTF-8) as hex, like the setup page sends it.
  const std::string ssid = "iPhone von Karim", pass = "p\xC3\xA4sswort 1";
  auto hex = [](const std::string& s) {
    static const char* k = "0123456789abcdef";
    std::string h;
    for (unsigned char ch : s) {
      h += k[ch >> 4];
      h += k[ch & 15];
    }
    return h;
  };
  const std::string line = "wifi addhex " + hex(ssid) + " " + hex(pass);
  REQUIRE(parseNetCommand(line.c_str(), c, err, sizeof(err)));
  CHECK(ssid == c.a);
  CHECK(pass == c.b);
  CHECK(!parseNetCommand("wifi addhex 4g 12345678", c, err, sizeof(err)));   // bad hex
  CHECK(!parseNetCommand("wifi addhex 414 12345678", c, err, sizeof(err)));  // odd length
  CHECK(!parseNetCommand("wifi addhex 0041", c, err, sizeof(err)));          // NUL byte
  REQUIRE(parseNetCommand("wifi clear", c, err, sizeof(err)));
  CHECK(c.type == NetCommandType::WifiClear);
  CHECK(!parseNetCommand("wifi bogus", c, err, sizeof(err)));

  REQUIRE(parseNetCommand("spotify", c, err, sizeof(err)));
  CHECK(c.type == NetCommandType::SpotifyStatus);
  const std::string refresh(131, 'A');
  const std::string set = "spotify set 0123456789abcdef0123456789abcdef " + refresh;
  REQUIRE(set.size() < static_cast<size_t>(cfg::kConsoleLineMax));
  REQUIRE(parseNetCommand(set.c_str(), c, err, sizeof(err)));
  CHECK(c.type == NetCommandType::SpotifySet);
  CHECK(std::strcmp(c.a, "0123456789abcdef0123456789abcdef") == 0);
  CHECK(refresh == c.b);
  CHECK(!parseNetCommand("spotify set id", c, err, sizeof(err)));
  CHECK(!parseNetCommand("spotify set short tok", c, err, sizeof(err)));
  REQUIRE(parseNetCommand("spotify off", c, err, sizeof(err)));
  CHECK(c.type == NetCommandType::SpotifyOff);
}

// ---------------------------------------------------------------- store + app

TEST_CASE("unit", artwork_store_takes_robot_fetched_covers) {
  static ArtworkMemory mem;
  mem = ArtworkMemory{};
  ArtworkStore st(mem);
  const uint32_t key = artworkKey("Queen", "A Night At The Opera", "Bohemian Rhapsody");
  CHECK(st.setCurrent(key, 0));
  CHECK(st.view(0) == ArtView::Unavailable);  // nobody can send one
  st.setLocalFetch(true, 0);
  CHECK(st.view(60000) == ArtView::Loading);  // the robot fetches it: no timeout
  static uint16_t px[kArtPixels];
  for (int i = 0; i < kArtPixels; ++i) px[i] = static_cast<uint16_t>(i);
  CHECK(st.storePixels(key, px, 100) == ArtAccept::Stored);
  st.setLocalFetch(false, 100);
  CHECK(st.view(100) == ArtView::Ready);
  CHECK(!st.needsCover());
  REQUIRE(st.currentPixels() != nullptr);
  CHECK(st.currentPixels()[95] == 95);
  CHECK(st.storePixels(0, px, 100) == ArtAccept::Invalid);
  CHECK(st.storePixels(key + 1, px, 100) == ArtAccept::StoredNotCurrent);
}

TEST_CASE("unit", emulator_answers_wifi_commands_without_network) {
  test::SimHarness h(5);
  h.out.text_.clear();
  h.cmd("wifi add Home Secret123");
  CHECK(h.out.text_.find("only on the robot") != std::string::npos);
  h.out.text_.clear();
  h.cmd("spotify");
  CHECK(h.out.text_.find("only on the robot") != std::string::npos);
  h.out.text_.clear();
  h.cmd("help");
  CHECK(h.out.text_.find("spotify set") != std::string::npos);
}
