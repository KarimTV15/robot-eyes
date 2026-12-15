#include "ConnectionPresence.h"

#include "protocol_config.h"

namespace re {

const char* presenceLabel(PresencePhase p) {
  switch (p) {
    case PresencePhase::NotConnected: return "Nicht verbunden";
    case PresencePhase::Connecting: return "Verbindung wird hergestellt";
    case PresencePhase::Connected: return "Verbunden";
    case PresencePhase::Syncing: return "Synchronisierung";
    case PresencePhase::Lost: return "Verbindung verloren";
    case PresencePhase::Reconnecting: return "Erneuter Verbindungsversuch";
  }
  return "";
}

const char* presenceName(PresencePhase p) {
  switch (p) {
    case PresencePhase::NotConnected: return "not-connected";
    case PresencePhase::Connecting: return "connecting";
    case PresencePhase::Connected: return "connected";
    case PresencePhase::Syncing: return "syncing";
    case PresencePhase::Lost: return "lost";
    case PresencePhase::Reconnecting: return "reconnecting";
  }
  return "";
}

void ConnectionPresence::begin(uint32_t nowMs) {
  phase_ = PresencePhase::NotConnected;
  connected_ = false;
  lostSinceBoot_ = false;
  bootMs_ = nowMs;
  lastLossMs_ = 0;
  connects_ = 0;
  losses_ = 0;
}

void ConnectionPresence::onConnect(uint32_t nowMs) {
  static_cast<void>(nowMs);
  if (connected_) return;  // duplicate event
  connected_ = true;
  ++connects_;
  phase_ = PresencePhase::Connecting;
}

void ConnectionPresence::onDisconnect(uint32_t nowMs) {
  if (!connected_) return;  // duplicate event
  connected_ = false;
  lostSinceBoot_ = true;
  lastLossMs_ = nowMs;
  ++losses_;
  phase_ = PresencePhase::Lost;
}

void ConnectionPresence::update(bool connected, bool ready, bool syncing, uint32_t nowMs) {
  // Keep in step even if an event was missed.
  if (connected && !connected_) onConnect(nowMs);
  if (!connected && connected_) onDisconnect(nowMs);
  if (connected_) {
    phase_ = syncing ? PresencePhase::Syncing : ready ? PresencePhase::Connected : PresencePhase::Connecting;
    return;
  }
  const bool waitingForPhone = knownPhone_ || lostSinceBoot_;
  const uint32_t since = lostSinceBoot_ ? nowMs - lastLossMs_ : nowMs - bootMs_;
  if (lostSinceBoot_ && since < proto::kLostShowMs) phase_ = PresencePhase::Lost;
  else if (waitingForPhone && since < proto::kReconnectWaitMs) phase_ = PresencePhase::Reconnecting;
  else phase_ = PresencePhase::NotConnected;
}

bool ConnectionPresence::wantsFastAdvertising(uint32_t nowMs) const {
  if (connected_) return false;
  const uint32_t since = lostSinceBoot_ ? nowMs - lastLossMs_ : nowMs - bootMs_;
  return since < proto::kAdvFastWindowMs;
}

}  // namespace re
