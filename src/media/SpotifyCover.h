// Album covers straight from Spotify (MEDIA_INTEGRATION.md, SPOTIFY_COVER.md).
// The iPhone's media service (AMS) gives title and artist but never artwork.
// With Wi-Fi (home network or the iPhone's hotspot) the robot asks the
// Spotify Web API what the signed-in account is playing, checks that it is
// the same track AMS reports, downloads the cover and scales it to the
// robot's 96x96 RGB565 cover format.
//
// This file is the platform-independent part: JSON parsing, track matching,
// scaling and the scheduler that decides what the network task does next.
// No heap allocation, no platform code; unit-tested on the desktop.
#pragma once

#include <cstddef>
#include <cstdint>

namespace re {

// ---------------------------------------------------------------- parsing

struct SpotifyTrack {
  bool isPlaying = false;
  char type[12] = {};     // "track" or "episode"
  char title[96] = {};
  char artist[80] = {};   // first artist (track) or show name (episode)
  char album[80] = {};
  char imageUrl[192] = {};
  int imageWidth = 0;
};

// GET /v1/me/player/currently-playing (HTTP 200 body). False if the body is
// not valid JSON or has no item (ads, nothing selected).
bool parseSpotifyPlaying(const char* json, size_t len, SpotifyTrack& out);

struct SpotifyToken {
  char access[512] = {};
  uint32_t expiresInSec = 0;
  char refresh[256] = {};  // empty if Spotify kept the old refresh token
};

// POST https://accounts.spotify.com/api/token (refresh_token grant).
bool parseSpotifyToken(const char* json, size_t len, SpotifyToken& out);

// The error code of a failed token request ("invalid_grant", ...), or "".
void parseSpotifyError(const char* json, size_t len, char* out, size_t cap);

// Whether the Spotify track is the one the iPhone reports over AMS. Case and
// punctuation are ignored; "Song - Remastered 2011" matches "Song".
bool spotifyMatches(const SpotifyTrack& t, const char* amsTitle, const char* amsArtist);

// ---------------------------------------------------------------- scaling

// Centre-crops an RGB888 image to a square and averages it down to
// outSize x outSize RGB565 (native values, like ArtworkSlot::px).
void scaleCoverRgb888(const uint8_t* rgb, int w, int h, uint16_t* out, int outSize);

// ---------------------------------------------------------------- scheduler

enum class CoverStep : uint8_t {
  None = 0,
  ConnectWifi,
  RefreshToken,
  QueryPlaying,
  FetchImage,
  DisconnectWifi,
};
const char* coverStepName(CoverStep s);

enum class CoverStatus : uint8_t {
  NotSetUp = 0,  // no Spotify login or no Wi-Fi network stored
  Idle,          // nothing to fetch right now
  NoWifi,        // no stored network reachable (retrying with backoff)
  Working,       // fetching a cover
  LoginExpired,  // Spotify rejected the stored login: set it up again
  RateLimited,   // Spotify said "slow down" (Retry-After)
  Error,         // network or server error (retrying with backoff)
};
const char* coverStatusName(CoverStatus s);

enum class PlayingResult : uint8_t {
  Match = 0,     // same track as AMS, image URL known
  NoMatch,       // Spotify plays something else (or AMS is ahead)
  Nothing,       // HTTP 204 / no item: Spotify plays nothing
  NoImage,       // same track, but Spotify has no cover for it
  AuthError,     // HTTP 401: access token expired
  RateLimited,   // HTTP 429
  Error,         // anything else
};

// Timing (ms). Spotify may report a new track a moment after AMS, so a
// mismatch is retried a few times before the robot gives up on that track.
constexpr uint32_t kCoverRetryMs[] = {1500, 2500, 4000, 7000, 12000};
constexpr int kCoverMaxQueries = 1 + static_cast<int>(sizeof(kCoverRetryMs) / sizeof(kCoverRetryMs[0]));
constexpr uint32_t kCoverWifiBackoffMinMs = 10000;
constexpr uint32_t kCoverWifiBackoffMaxMs = 300000;
constexpr uint32_t kCoverErrorBackoffMinMs = 5000;
constexpr uint32_t kCoverErrorBackoffMaxMs = 120000;
constexpr uint32_t kCoverIdleDisconnectMs = 180000;  // Wi-Fi off after 3 min without work
constexpr uint32_t kCoverTokenMarginMs = 60000;      // refresh 1 min before expiry

class CoverAgent {
 public:
  // Spotify login and at least one Wi-Fi network stored.
  void setConfigured(bool configured, uint32_t nowMs);
  // The track the robot shows and has no cover for (key 0 = nothing to do).
  // Same key again: no effect. A new key restarts the attempts.
  void setWanted(uint32_t key, const char* title, const char* artist, uint32_t nowMs);

  CoverStep next(uint32_t nowMs) const;

  // Results of the steps, reported by the network task.
  void onWifi(bool up, uint32_t nowMs);
  void onToken(bool ok, uint32_t expiresInSec, bool loginRejected, uint32_t nowMs);
  void onPlaying(PlayingResult r, uint32_t retryAfterSec, uint32_t nowMs);
  void onImage(bool ok, uint32_t nowMs);
  void onDisconnected(uint32_t nowMs);

  CoverStatus status(uint32_t nowMs) const;
  bool wifiUp() const { return wifi_; }
  bool tokenValid(uint32_t nowMs) const;
  // The key the agent is fetching a cover for (0 = none): the music screen
  // shows "loading" meanwhile.
  uint32_t fetchingKey() const { return active() ? key_ : 0; }
  uint32_t wantedKey() const { return key_; }
  const char* wantedTitle() const { return title_; }
  const char* wantedArtist() const { return artist_; }

  uint32_t delivered() const { return delivered_; }
  uint32_t gaveUp() const { return gaveUp_; }

 private:
  bool active() const { return configured_ && !loginBad_ && key_ != 0 && !done_; }
  void finishKey(bool ok, uint32_t nowMs);
  static uint32_t grow(uint32_t cur, uint32_t lo, uint32_t hi);
  static bool due(uint32_t nowMs, uint32_t at) { return static_cast<int32_t>(nowMs - at) >= 0; }

  bool configured_ = false;
  bool loginBad_ = false;
  bool wifi_ = false;
  uint32_t lastWorkMs_ = 0;

  uint32_t key_ = 0;
  char title_[96] = {};
  char artist_[80] = {};
  bool done_ = false;
  bool imagePending_ = false;
  int queries_ = 0;
  int imageTries_ = 0;
  uint32_t nextQueryAt_ = 0;

  uint32_t wifiRetryAt_ = 0;
  uint32_t wifiBackoff_ = 0;
  bool wifiFailed_ = false;

  bool tokenOk_ = false;
  uint32_t tokenExpiresAt_ = 0;
  uint32_t tokenRetryAt_ = 0;

  uint32_t errorBackoff_ = 0;
  uint32_t blockedUntil_ = 0;  // error backoff or Retry-After
  bool rateLimited_ = false;
  bool lastError_ = false;
  int authStrikes_ = 0;  // 401s in a row (a fresh token that fails too = error)

  uint32_t delivered_ = 0;
  uint32_t gaveUp_ = 0;
};

// ---------------------------------------------------------------- commands

// "wifi ..." and "spotify ..." console lines (case of values is kept).
enum class NetCommandType : uint8_t {
  None = 0,
  WifiStatus,
  WifiAdd,    // ssid + password
  WifiClear,
  SpotifyStatus,
  SpotifySet,  // client id + refresh token
  SpotifyOff,
};

constexpr int kWifiMaxNetworks = 3;

struct NetCommand {
  NetCommandType type = NetCommandType::None;
  char a[65] = {};   // ssid (max 32 bytes) / client id
  char b[257] = {};  // password (max 63 bytes) / refresh token
};

// True if the line starts with "wifi" or "spotify" (then it is handled here,
// never by the eyes console).
bool isNetCommandLine(const char* line);
// Parses one such line. "wifi addhex <hex ssid> <hex password>" carries any
// characters (spaces, umlauts); the setup page uses it.
bool parseNetCommand(const char* line, NetCommand& out, char* err, int errLen);

}  // namespace re
