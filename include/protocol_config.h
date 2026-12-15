// Robot To-Do BLE protocol constants (protocol version 1), see BLE_PROTOCOL.md.
// Everything shared with the web app comes from protocol/protocol.json via the
// generated header; only robot-side settings live here.
#pragma once

#include <cstddef>
#include <cstdint>

#include "protocol_generated.h"

namespace proto {

constexpr const char* kFirmwareVersion = "0.5.0";

// Robot-side behaviour.
constexpr uint32_t kSaveDebounceMs = 500;  // persist robot-side toggles after this quiet time

// BLE link security. true: COMMAND/DATA/ACK/STATUS need an encrypted,
// MITM-authenticated link (LE Secure Connections, 6-digit passkey shown on the
// robot, bonding). false: open characteristics - only for bring-up/debugging
// (build flag -DROBOT_BLE_OPEN=1).
#if defined(ROBOT_BLE_OPEN) && ROBOT_BLE_OPEN
constexpr bool kBleRequireSecurity = false;
#else
constexpr bool kBleRequireSecurity = true;
#endif

// Advertising (PAIRING.md). The robot solicits Apple's Media Service (AMS,
// AD type 0x15): iOS then lists it under Settings > Bluetooth, where it is
// paired once like an accessory; the bond is stored on both sides. Our own
// service UUID and the full name move to the scan response.
constexpr bool kBleSolicitAms = true;
// Advertise fast for this long after boot or a lost connection (quick
// reconnect), then slowly (less radio time, still found by iOS).
constexpr uint32_t kAdvFastWindowMs = 30000;
constexpr uint16_t kAdvFastIntervalMs = 30;
constexpr uint16_t kAdvSlowIntervalMs = 211;   // Apple-listed slow interval 211.25 ms
// Robot-side connection display (ConnectionPresence).
constexpr uint32_t kLostShowMs = 5000;          // "Verbindung verloren"
constexpr uint32_t kReconnectWaitMs = 15u * 60u * 1000u;  // then "Nicht verbunden"

}  // namespace proto
