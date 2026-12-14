// Small deterministic pseudo random generator (xorshift32).
// Deterministic seeding keeps tests reproducible; no heap, no global state.
#pragma once

#include <cstdint>

namespace re {

class Random {
 public:
  explicit Random(uint32_t seed = 0x12345678u) { setSeed(seed); }

  void setSeed(uint32_t seed) { state_ = seed ? seed : 0x9E3779B9u; }

  uint32_t nextU32() {
    uint32_t x = state_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state_ = x;
    return x;
  }

  // Uniform float in [0, 1).
  float next01() { return (nextU32() >> 8) * (1.0f / 16777216.0f); }

  float range(float lo, float hi) { return lo + (hi - lo) * next01(); }

  // Uniform integer in [lo, hi] (inclusive).
  int rangeInt(int lo, int hi) {
    if (hi <= lo) return lo;
    uint32_t span = static_cast<uint32_t>(hi - lo) + 1u;
    return lo + static_cast<int>(nextU32() % span);
  }

  uint32_t rangeU32(uint32_t lo, uint32_t hi) {
    if (hi <= lo) return lo;
    return lo + nextU32() % (hi - lo + 1u);
  }

  bool chance(float p) { return next01() < p; }

 private:
  uint32_t state_;
};

}  // namespace re
