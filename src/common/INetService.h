// Optional network service of the platform: Wi-Fi and the Spotify cover
// fetcher on the ESP32 (SPOTIFY_COVER.md). The emulator has none.
#pragma once

namespace re {

class IOutput;

class INetService {
 public:
  virtual ~INetService() = default;
  // Handles one "wifi ..." or "spotify ..." console line and writes the
  // answer ("OK ..." / "ERR ..." / status lines).
  virtual void command(const char* line, IOutput& out) = 0;
};

}  // namespace re
