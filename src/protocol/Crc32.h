// CRC-32 (IEEE 802.3, reflected polynomial 0xEDB88320), table-free so it
// costs no RAM on the ESP32. Same algorithm as zlib's crc32().
#pragma once

#include <cstddef>
#include <cstdint>

namespace proto {

inline uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t len) {
  crc = ~crc;
  for (size_t i = 0; i < len; ++i) {
    crc ^= data[i];
    for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

inline uint32_t crc32(const uint8_t* data, size_t len) { return crc32Update(0, data, len); }

}  // namespace proto
