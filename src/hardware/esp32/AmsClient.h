// Apple Media Service (AMS) client: reads what the iPhone is playing (title,
// artist, album, play state, position) and sends play/pause/next/previous.
//
// AMS is a GATT service that iOS itself offers on an encrypted Bluetooth LE
// connection. The robot uses the connection that the web app (Bluefy)
// opened: once that link is encrypted (paired with the passkey) the robot,
// as GATT client on the same link, looks for the service. So music info is
// only available while that connection exists. AMS sends no album art.
//
// Unverified on a real iPhone so far (MEDIA_INTEGRATION.md). The NimBLE C
// API is used directly because the Arduino BLE client class only supports
// connections it opens itself. All NimBLE callbacks run on the BLE host
// task; the state is copied under a mutex.
#pragma once

#include <cstdint>

#include "media/Media.h"

namespace re {

class AmsClient : public IMediaSource {
 public:
  // Call after BLE.begin(). Registers a GAP event listener.
  bool begin();
  // Retries a failed discovery while the link lasts. Main loop.
  void update(uint32_t nowMs);

  void snapshot(MediaState& out) const override;
  uint32_t version() const override;
  bool send(MediaCommand cmd) override;

  // Diagnostics (serial "media").
  uint32_t notifications() const;
  int lastError() const;
};

}  // namespace re
