// BLE advertising payloads (legacy, 31 bytes each). Platform independent so
// the layout is unit-tested on the desktop; the ESP32 transport hands the
// bytes to the stack unchanged.
#pragma once

#include <cstddef>
#include <cstdint>

namespace re {
namespace adv {

constexpr size_t kLegacyMax = 31;

// AD types (Bluetooth Core Supplement, part A).
constexpr uint8_t kFlags = 0x01;
constexpr uint8_t kComplete128 = 0x07;
constexpr uint8_t kShortName = 0x08;
constexpr uint8_t kCompleteName = 0x09;
constexpr uint8_t kSolicit128 = 0x15;

struct Payload {
  uint8_t data[kLegacyMax] = {};
  size_t len = 0;
  // Appends one AD structure; false (and nothing added) if it does not fit.
  bool add(uint8_t type, const uint8_t* bytes, size_t n);
  // Finds an AD structure; returns its value bytes or nullptr.
  const uint8_t* find(uint8_t type, size_t& n) const;
};

// "89D3502B-0F36-..." -> 16 bytes in on-air (little-endian) order.
bool uuid128(const char* text, uint8_t out[16]);

// solicitAms = true: advertising = flags + AMS solicitation + short name,
// scan response = our service UUID + complete name. false: the previous
// layout (flags + service UUID; name in the scan response).
bool build(Payload& advertising, Payload& scanResponse, bool solicitAms, const char* serviceUuid,
           const char* deviceName);

}  // namespace adv
}  // namespace re
