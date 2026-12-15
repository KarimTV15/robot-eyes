// What the robot shows about the iPhone connection (PAIRING.md). The robot
// is the BLE peripheral: it cannot dial the phone, it advertises and the
// phone (iOS for a paired accessory, or the open web app) reconnects. This
// class turns link events into the six German states and tells the
// transport when to advertise fast or slowly. Pure logic, no platform code.
#pragma once

#include <cstdint>

namespace re {

enum class PresencePhase : uint8_t {
  NotConnected = 0,  // "Nicht verbunden": no phone known / waited long enough
  Connecting,        // "Verbindung wird hergestellt": link up, not ready yet
  Connected,         // "Verbunden"
  Syncing,           // "Synchronisierung"
  Lost,              // "Verbindung verloren": a few seconds after a drop
  Reconnecting,      // "Erneuter Verbindungsversuch": waiting for the known phone
};

const char* presenceLabel(PresencePhase p);       // German, for the robot UI
const char* presenceName(PresencePhase p);        // English, for logs/tests

class ConnectionPresence {
 public:
  void begin(uint32_t nowMs);
  // A phone was paired (bond stored) - from now on the robot waits for it.
  void setKnownPhone(bool known) { knownPhone_ = known; }
  bool knownPhone() const { return knownPhone_; }

  void onConnect(uint32_t nowMs);
  void onDisconnect(uint32_t nowMs);
  // Called every update with the link's view (ready = subscribed / usable,
  // syncing = a transfer or save is running).
  void update(bool connected, bool ready, bool syncing, uint32_t nowMs);

  PresencePhase phase() const { return phase_; }
  // Fast advertising right after boot or a drop, slow otherwise.
  bool wantsFastAdvertising(uint32_t nowMs) const;

  uint32_t connects() const { return connects_; }
  uint32_t losses() const { return losses_; }
  uint32_t lastLossMs() const { return lastLossMs_; }

 private:
  PresencePhase phase_ = PresencePhase::NotConnected;
  bool connected_ = false;
  bool knownPhone_ = false;
  bool lostSinceBoot_ = false;
  uint32_t bootMs_ = 0;
  uint32_t lastLossMs_ = 0;
  uint32_t connects_ = 0;
  uint32_t losses_ = 0;
};

}  // namespace re
