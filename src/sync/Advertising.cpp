#include "Advertising.h"

#include <cstring>

#include "../media/AmsParser.h"

namespace re {
namespace adv {

bool Payload::add(uint8_t type, const uint8_t* bytes, size_t n) {
  if (n > 29 || len + 2 + n > kLegacyMax) return false;
  data[len++] = static_cast<uint8_t>(n + 1);
  data[len++] = type;
  if (n) std::memcpy(data + len, bytes, n);
  len += n;
  return true;
}

const uint8_t* Payload::find(uint8_t type, size_t& n) const {
  size_t i = 0;
  while (i + 1 < len) {
    const size_t l = data[i];
    if (l == 0 || i + 1 + l > len) return nullptr;
    if (data[i + 1] == type) {
      n = l - 1;
      return data + i + 2;
    }
    i += 1 + l;
  }
  return nullptr;
}

namespace {
int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}
}  // namespace

bool uuid128(const char* text, uint8_t out[16]) {
  if (!text) return false;
  uint8_t be[16];
  int k = 0;
  for (const char* p = text; *p; ++p) {
    if (*p == '-') continue;
    const int hi = hexValue(*p);
    const int lo = p[1] ? hexValue(p[1]) : -1;
    if (hi < 0 || lo < 0 || k >= 16) return false;
    be[k++] = static_cast<uint8_t>(hi << 4 | lo);
    ++p;
  }
  if (k != 16) return false;
  for (int i = 0; i < 16; ++i) out[i] = be[15 - i];
  return true;
}

bool build(Payload& a, Payload& s, bool solicitAms, const char* serviceUuid, const char* deviceName) {
  a = Payload{};
  s = Payload{};
  uint8_t svc[16];
  if (!uuid128(serviceUuid, svc)) return false;
  const uint8_t flags = 0x06;  // LE general discoverable, BR/EDR not supported
  if (!a.add(kFlags, &flags, 1)) return false;
  const size_t nameLen = std::strlen(deviceName);
  if (solicitAms) {
    uint8_t ams128[16];
    if (!uuid128(ams::kServiceUuid, ams128) || !a.add(kSolicit128, ams128, 16)) return false;
    // A short name in the advertisement for scanners that skip scan responses.
    const size_t room = kLegacyMax - a.len - 2;
    const char* space = std::strchr(deviceName, ' ');
    size_t shortLen = space ? static_cast<size_t>(space - deviceName) : nameLen;
    if (shortLen > room) shortLen = room;
    if (shortLen > 0) a.add(kShortName, reinterpret_cast<const uint8_t*>(deviceName), shortLen);
    if (!s.add(kComplete128, svc, 16)) return false;
  } else {
    if (!a.add(kComplete128, svc, 16)) return false;
  }
  return s.add(kCompleteName, reinterpret_cast<const uint8_t*>(deviceName), nameLen);
}

}  // namespace adv
}  // namespace re
