#include "SpotifyCover.h"

#include <cstdio>
#include <cstring>

#include "../protocol/Json.h"

namespace re {

using proto::JsonArrayIter;
using proto::JsonType;
using proto::JsonView;

namespace {

void copyStr(char* out, size_t cap, const char* s) {
  if (cap == 0) return;
  std::snprintf(out, cap, "%s", s ? s : "");
}

// Picks the image whose width is closest to 300 px (big enough for 96x96,
// small enough to decode quickly). Spotify lists 640, 300 and 64.
void pickImage(const JsonView& images, SpotifyTrack& out) {
  if (images.type() != JsonType::Array) return;
  JsonArrayIter it(images);
  JsonView img;
  int bestScore = -1;
  while (it.next(img)) {
    char url[sizeof(out.imageUrl)];
    if (!img.getString("url", url, sizeof(url))) continue;
    int64_t w = 0;
    if (!img.getInt64("width", w)) w = 0;
    // Prefer >= 192 px (a 2x average down to 96), then the smallest of those.
    int score;
    if (w >= 192) score = 100000 - static_cast<int>(w);
    else if (w > 0) score = static_cast<int>(w);
    else score = 1;  // unknown size: last resort
    if (score > bestScore) {
      bestScore = score;
      copyStr(out.imageUrl, sizeof(out.imageUrl), url);
      out.imageWidth = static_cast<int>(w);
    }
  }
}

// Lower-case ASCII letters and digits; UTF-8 bytes kept; everything else
// (spaces, punctuation) dropped.
size_t normalize(const char* s, char* out, size_t cap, bool stopAtVersion) {
  size_t n = 0;
  if (!s) {
    out[0] = '\0';
    return 0;
  }
  for (const char* p = s; *p && n + 1 < cap; ++p) {
    if (stopAtVersion && p != s) {
      // "Title - Remastered 2011", "Title (Live)", "Title [Remix]"
      if ((p[0] == ' ' && p[1] == '-' && p[2] == ' ') || (p[0] == ' ' && (p[1] == '(' || p[1] == '['))) break;
    }
    unsigned char c = static_cast<unsigned char>(*p);
    if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c + 32);
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c >= 0x80) out[n++] = static_cast<char>(c);
  }
  out[n] = '\0';
  return n;
}

bool sameTitle(const char* a, const char* b) {
  char na[128], nb[128];
  normalize(a, na, sizeof(na), false);
  normalize(b, nb, sizeof(nb), false);
  if (na[0] && std::strcmp(na, nb) == 0) return true;
  normalize(a, na, sizeof(na), true);
  normalize(b, nb, sizeof(nb), true);
  return na[0] && std::strcmp(na, nb) == 0;
}

int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool fromHex(const char* hex, char* out, size_t cap) {
  const size_t n = std::strlen(hex);
  if (n % 2 != 0 || n / 2 + 1 > cap) return false;
  for (size_t i = 0; i < n / 2; ++i) {
    const int hi = hexVal(hex[2 * i]), lo = hexVal(hex[2 * i + 1]);
    if (hi < 0 || lo < 0) return false;
    const char c = static_cast<char>(hi << 4 | lo);
    if (c == '\0') return false;
    out[i] = c;
  }
  out[n / 2] = '\0';
  return true;
}

bool eqi(const char* a, const char* b) {
  for (; *a && *b; ++a, ++b) {
    char x = *a, y = *b;
    if (x >= 'A' && x <= 'Z') x = static_cast<char>(x + 32);
    if (y >= 'A' && y <= 'Z') y = static_cast<char>(y + 32);
    if (x != y) return false;
  }
  return *a == *b;
}

void setErr(char* err, int errLen, const char* msg) {
  if (err && errLen > 0) std::snprintf(err, static_cast<size_t>(errLen), "%s", msg);
}

bool validSsid(const char* s) {
  const size_t n = std::strlen(s);
  return n >= 1 && n <= 32;
}

bool validPassword(const char* s) {
  const size_t n = std::strlen(s);
  return n == 0 || (n >= 8 && n <= 63);  // open network or WPA2/WPA3 passphrase
}

bool validToken(const char* s, size_t minLen, size_t maxLen) {
  const size_t n = std::strlen(s);
  if (n < minLen || n > maxLen) return false;
  for (const char* p = s; *p; ++p) {
    const unsigned char c = static_cast<unsigned char>(*p);
    if (c <= ' ' || c >= 0x7F) return false;
  }
  return true;
}

}  // namespace

// ---------------------------------------------------------------- parsing

bool parseSpotifyPlaying(const char* json, size_t len, SpotifyTrack& out) {
  out = SpotifyTrack{};
  const JsonView root = proto::jsonParse(json, len, 24);
  if (root.type() != JsonType::Object) return false;
  bool playing = false;
  if (root.getBool("is_playing", playing)) out.isPlaying = playing;
  JsonView item;
  if (!root.get("item", item) || item.type() != JsonType::Object) return false;
  if (!item.getString("type", out.type, sizeof(out.type))) copyStr(out.type, sizeof(out.type), "track");
  if (!item.getString("name", out.title, sizeof(out.title))) return false;

  if (std::strcmp(out.type, "episode") == 0) {
    JsonView show;
    if (item.get("show", show)) {
      show.getString("name", out.artist, sizeof(out.artist));
      out.album[0] = '\0';
      JsonView images;
      if (item.get("images", images)) pickImage(images, out);
      if (!out.imageUrl[0] && show.get("images", images)) pickImage(images, out);
    }
    return true;
  }

  JsonView artists;
  if (item.get("artists", artists) && artists.type() == JsonType::Array) {
    JsonArrayIter it(artists);
    JsonView a;
    if (it.next(a)) a.getString("name", out.artist, sizeof(out.artist));
  }
  JsonView album;
  if (item.get("album", album) && album.type() == JsonType::Object) {
    album.getString("name", out.album, sizeof(out.album));
    JsonView images;
    if (album.get("images", images)) pickImage(images, out);
  }
  return true;
}

bool parseSpotifyToken(const char* json, size_t len, SpotifyToken& out) {
  out = SpotifyToken{};
  const JsonView root = proto::jsonParse(json, len, 8);
  if (root.type() != JsonType::Object) return false;
  if (!root.getString("access_token", out.access, sizeof(out.access)) || !out.access[0]) return false;
  int64_t exp = 0;
  if (!root.getInt64("expires_in", exp) || exp <= 0) exp = 3600;
  if (exp > 86400) exp = 86400;
  out.expiresInSec = static_cast<uint32_t>(exp);
  if (!root.getString("refresh_token", out.refresh, sizeof(out.refresh))) out.refresh[0] = '\0';
  return true;
}

void parseSpotifyError(const char* json, size_t len, char* out, size_t cap) {
  if (cap == 0) return;
  out[0] = '\0';
  const JsonView root = proto::jsonParse(json, len, 8);
  if (root.type() != JsonType::Object) return;
  JsonView e;
  if (!root.get("error", e)) return;
  if (e.type() == JsonType::String) {
    e.asString(out, cap);
  } else if (e.type() == JsonType::Object) {
    e.getString("message", out, cap);
  }
}

bool spotifyMatches(const SpotifyTrack& t, const char* amsTitle, const char* amsArtist) {
  if (!t.title[0] || !amsTitle || !amsTitle[0]) return false;
  if (!sameTitle(t.title, amsTitle)) return false;
  if (!amsArtist || !amsArtist[0] || !t.artist[0]) return true;
  char na[96], ns[96];
  normalize(amsArtist, na, sizeof(na), false);
  normalize(t.artist, ns, sizeof(ns), false);
  if (!ns[0] || !na[0]) return true;
  // AMS may list several artists ("A, B"); Spotify's first must be in it.
  return std::strstr(na, ns) != nullptr || std::strstr(ns, na) != nullptr;
}

// ---------------------------------------------------------------- scaling

void scaleCoverRgb888(const uint8_t* rgb, int w, int h, uint16_t* out, int outSize) {
  if (!rgb || !out || w <= 0 || h <= 0 || outSize <= 0) return;
  const int side = w < h ? w : h;
  const int x0 = (w - side) / 2;
  const int y0 = (h - side) / 2;
  for (int oy = 0; oy < outSize; ++oy) {
    int sy0 = y0 + oy * side / outSize;
    int sy1 = y0 + (oy + 1) * side / outSize;
    if (sy1 <= sy0) sy1 = sy0 + 1;
    for (int ox = 0; ox < outSize; ++ox) {
      int sx0 = x0 + ox * side / outSize;
      int sx1 = x0 + (ox + 1) * side / outSize;
      if (sx1 <= sx0) sx1 = sx0 + 1;
      uint32_t r = 0, g = 0, b = 0, n = 0;
      for (int sy = sy0; sy < sy1; ++sy) {
        const uint8_t* row = rgb + (static_cast<size_t>(sy) * w + sx0) * 3;
        for (int sx = sx0; sx < sx1; ++sx, row += 3) {
          r += row[0];
          g += row[1];
          b += row[2];
          ++n;
        }
      }
      r = (r + n / 2) / n;
      g = (g + n / 2) / n;
      b = (b + n / 2) / n;
      out[oy * outSize + ox] = static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
    }
  }
}

// ---------------------------------------------------------------- scheduler

const char* coverStepName(CoverStep s) {
  switch (s) {
    case CoverStep::None: return "none";
    case CoverStep::ConnectWifi: return "connect-wifi";
    case CoverStep::RefreshToken: return "refresh-token";
    case CoverStep::QueryPlaying: return "query-playing";
    case CoverStep::FetchImage: return "fetch-image";
    case CoverStep::DisconnectWifi: return "disconnect-wifi";
  }
  return "";
}

const char* coverStatusName(CoverStatus s) {
  switch (s) {
    case CoverStatus::NotSetUp: return "not set up";
    case CoverStatus::Idle: return "ready";
    case CoverStatus::NoWifi: return "no Wi-Fi reachable";
    case CoverStatus::Working: return "fetching cover";
    case CoverStatus::LoginExpired: return "Spotify login rejected - run the setup page again";
    case CoverStatus::RateLimited: return "Spotify rate limit - waiting";
    case CoverStatus::Error: return "network error - retrying";
  }
  return "";
}

uint32_t CoverAgent::grow(uint32_t cur, uint32_t lo, uint32_t hi) {
  if (cur < lo) return lo;
  const uint32_t n = cur * 2;
  return n > hi ? hi : n;
}

void CoverAgent::setConfigured(bool configured, uint32_t nowMs) {
  configured_ = configured;
  loginBad_ = false;
  tokenOk_ = false;
  tokenRetryAt_ = nowMs;
  wifiRetryAt_ = nowMs;
  wifiBackoff_ = 0;
  wifiFailed_ = false;
  errorBackoff_ = 0;
  blockedUntil_ = nowMs;
  rateLimited_ = false;
  lastError_ = false;
  authStrikes_ = 0;
  lastWorkMs_ = nowMs;
  // A track already waiting is tried again with the new settings.
  done_ = false;
  imagePending_ = false;
  queries_ = 0;
  imageTries_ = 0;
  nextQueryAt_ = nowMs;
}

void CoverAgent::setWanted(uint32_t key, const char* title, const char* artist, uint32_t nowMs) {
  if (key == key_) return;
  key_ = key;
  copyStr(title_, sizeof(title_), key ? title : "");
  copyStr(artist_, sizeof(artist_), key ? artist : "");
  done_ = false;
  imagePending_ = false;
  queries_ = 0;
  imageTries_ = 0;
  nextQueryAt_ = nowMs;
  if (key) lastWorkMs_ = nowMs;
}

bool CoverAgent::tokenValid(uint32_t nowMs) const {
  return tokenOk_ && static_cast<int32_t>(tokenExpiresAt_ - nowMs) > static_cast<int32_t>(kCoverTokenMarginMs);
}

CoverStep CoverAgent::next(uint32_t nowMs) const {
  if (!configured_ || loginBad_) return wifi_ ? CoverStep::DisconnectWifi : CoverStep::None;
  if (!active()) {
    if (wifi_ && nowMs - lastWorkMs_ >= kCoverIdleDisconnectMs) return CoverStep::DisconnectWifi;
    return CoverStep::None;
  }
  if (!wifi_) return due(nowMs, wifiRetryAt_) ? CoverStep::ConnectWifi : CoverStep::None;
  if (!due(nowMs, blockedUntil_)) return CoverStep::None;
  if (!tokenValid(nowMs)) return due(nowMs, tokenRetryAt_) ? CoverStep::RefreshToken : CoverStep::None;
  if (imagePending_) return CoverStep::FetchImage;
  if (queries_ < kCoverMaxQueries && due(nowMs, nextQueryAt_)) return CoverStep::QueryPlaying;
  return CoverStep::None;
}

void CoverAgent::onWifi(bool up, uint32_t nowMs) {
  wifi_ = up;
  lastWorkMs_ = nowMs;
  if (up) {
    wifiBackoff_ = 0;
    wifiFailed_ = false;
  } else {
    wifiFailed_ = true;
    wifiBackoff_ = grow(wifiBackoff_, kCoverWifiBackoffMinMs, kCoverWifiBackoffMaxMs);
    wifiRetryAt_ = nowMs + wifiBackoff_;
  }
}

void CoverAgent::onDisconnected(uint32_t nowMs) {
  wifi_ = false;
  wifiRetryAt_ = nowMs;
  lastWorkMs_ = nowMs;
}

void CoverAgent::onToken(bool ok, uint32_t expiresInSec, bool loginRejected, uint32_t nowMs) {
  lastWorkMs_ = nowMs;
  if (ok) {
    tokenOk_ = true;
    tokenExpiresAt_ = nowMs + expiresInSec * 1000u;
    errorBackoff_ = 0;
    lastError_ = false;
    return;
  }
  tokenOk_ = false;
  if (loginRejected) {
    loginBad_ = true;
    return;
  }
  lastError_ = true;
  errorBackoff_ = grow(errorBackoff_, kCoverErrorBackoffMinMs, kCoverErrorBackoffMaxMs);
  tokenRetryAt_ = nowMs + errorBackoff_;
}

void CoverAgent::onPlaying(PlayingResult r, uint32_t retryAfterSec, uint32_t nowMs) {
  lastWorkMs_ = nowMs;
  switch (r) {
    case PlayingResult::Match:
      ++queries_;
      authStrikes_ = 0;
      imagePending_ = true;
      imageTries_ = 0;
      lastError_ = false;
      rateLimited_ = false;
      errorBackoff_ = 0;
      return;
    case PlayingResult::NoMatch:
    case PlayingResult::Nothing:
      ++queries_;
      authStrikes_ = 0;
      lastError_ = false;
      rateLimited_ = false;
      errorBackoff_ = 0;
      if (queries_ >= kCoverMaxQueries) finishKey(false, nowMs);
      else nextQueryAt_ = nowMs + kCoverRetryMs[queries_ - 1];
      return;
    case PlayingResult::NoImage:
      ++queries_;
      authStrikes_ = 0;
      finishKey(false, nowMs);
      return;
    case PlayingResult::AuthError:
      // The access token expired early: get a new one. A second 401 right
      // after a fresh token is treated as an error (backoff), not a loop.
      tokenOk_ = false;
      if (++authStrikes_ <= 1) {
        tokenRetryAt_ = nowMs;
        return;
      }
      tokenRetryAt_ = nowMs + grow(errorBackoff_, kCoverErrorBackoffMinMs, kCoverErrorBackoffMaxMs);
      break;
    case PlayingResult::RateLimited: {
      rateLimited_ = true;
      uint32_t s = retryAfterSec == 0 ? 5 : retryAfterSec;
      if (s > 3600) s = 3600;
      blockedUntil_ = nowMs + s * 1000u;
      return;
    }
    case PlayingResult::Error:
      break;
  }
  lastError_ = true;
  errorBackoff_ = grow(errorBackoff_, kCoverErrorBackoffMinMs, kCoverErrorBackoffMaxMs);
  blockedUntil_ = nowMs + errorBackoff_;
}

void CoverAgent::onImage(bool ok, uint32_t nowMs) {
  lastWorkMs_ = nowMs;
  if (ok) {
    finishKey(true, nowMs);
    return;
  }
  if (++imageTries_ >= 2) {
    finishKey(false, nowMs);
    return;
  }
  blockedUntil_ = nowMs + kCoverErrorBackoffMinMs;
}

void CoverAgent::finishKey(bool ok, uint32_t nowMs) {
  done_ = true;
  imagePending_ = false;
  lastWorkMs_ = nowMs;
  if (ok) ++delivered_;
  else ++gaveUp_;
}

CoverStatus CoverAgent::status(uint32_t nowMs) const {
  if (!configured_) return CoverStatus::NotSetUp;
  if (loginBad_) return CoverStatus::LoginExpired;
  if (rateLimited_ && !due(nowMs, blockedUntil_)) return CoverStatus::RateLimited;
  if (!wifi_ && wifiFailed_) return CoverStatus::NoWifi;
  if (lastError_) return CoverStatus::Error;
  return active() ? CoverStatus::Working : CoverStatus::Idle;
}

// ---------------------------------------------------------------- commands

bool isNetCommandLine(const char* line) {
  if (!line) return false;
  while (*line == ' ' || *line == '\t') ++line;
  char word[8] = {};
  int n = 0;
  while (line[n] && line[n] != ' ' && line[n] != '\t' && line[n] != '\r' && line[n] != '\n' && n < 8) {
    word[n] = line[n];
    ++n;
  }
  if (n >= 8) return false;
  return eqi(word, "wifi") || eqi(word, "spotify");
}

bool parseNetCommand(const char* line, NetCommand& out, char* err, int errLen) {
  out = NetCommand{};
  setErr(err, errLen, "");
  if (!line) return false;
  char buf[400];
  if (std::strlen(line) >= sizeof(buf)) {
    setErr(err, errLen, "line too long");
    return false;
  }
  std::snprintf(buf, sizeof(buf), "%s", line);
  const char* tok[4] = {};
  int n = 0;
  char* p = buf;
  while (*p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') *p++ = '\0';
    if (!*p) break;
    if (n == 4) {
      setErr(err, errLen, "too many arguments (no spaces in values: use 'wifi addhex')");
      return false;
    }
    tok[n++] = p;
    while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') ++p;
  }
  if (n == 0) return false;

  if (eqi(tok[0], "wifi")) {
    if (n == 1) {
      out.type = NetCommandType::WifiStatus;
      return true;
    }
    if (eqi(tok[1], "clear") && n == 2) {
      out.type = NetCommandType::WifiClear;
      return true;
    }
    const bool hex = eqi(tok[1], "addhex");
    if ((hex || eqi(tok[1], "add")) && (n == 3 || n == 4)) {
      if (hex) {
        if (!fromHex(tok[2], out.a, sizeof(out.a)) || (n == 4 && !fromHex(tok[3], out.b, sizeof(out.b)))) {
          setErr(err, errLen, "wifi addhex: invalid hex");
          return false;
        }
      } else {
        copyStr(out.a, sizeof(out.a), tok[2]);
        copyStr(out.b, sizeof(out.b), n == 4 ? tok[3] : "");
      }
      if (!validSsid(out.a)) {
        setErr(err, errLen, "wifi: network name must be 1..32 bytes");
        return false;
      }
      if (!validPassword(out.b)) {
        setErr(err, errLen, "wifi: password must be empty (open network) or 8..63 characters");
        return false;
      }
      out.type = NetCommandType::WifiAdd;
      return true;
    }
    setErr(err, errLen, "usage: wifi | wifi add <name> [<password>] | wifi addhex <hex> [<hex>] | wifi clear");
    return false;
  }

  if (eqi(tok[0], "spotify")) {
    if (n == 1) {
      out.type = NetCommandType::SpotifyStatus;
      return true;
    }
    if (eqi(tok[1], "off") && n == 2) {
      out.type = NetCommandType::SpotifyOff;
      return true;
    }
    if (eqi(tok[1], "set") && n == 4) {
      if (!validToken(tok[2], 8, 64) || !validToken(tok[3], 16, 256)) {
        setErr(err, errLen, "spotify set: invalid client id or refresh token");
        return false;
      }
      copyStr(out.a, sizeof(out.a), tok[2]);
      copyStr(out.b, sizeof(out.b), tok[3]);
      out.type = NetCommandType::SpotifySet;
      return true;
    }
    setErr(err, errLen, "usage: spotify | spotify set <client id> <refresh token> | spotify off");
    return false;
  }
  setErr(err, errLen, "not a wifi/spotify command");
  return false;
}

}  // namespace re
