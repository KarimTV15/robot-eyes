// Basic value types shared by every module. No platform dependencies.
#pragma once

#include <cstdint>

namespace re {

struct Vec2 {
  float x = 0.0f;
  float y = 0.0f;
};

// Integer rectangle, x1/y1 exclusive.
struct Rect {
  int x0 = 0;
  int y0 = 0;
  int x1 = 0;
  int y1 = 0;

  bool empty() const { return x1 <= x0 || y1 <= y0; }
  int width() const { return x1 - x0; }
  int height() const { return y1 - y0; }

  static Rect unite(const Rect& a, const Rect& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    return Rect{a.x0 < b.x0 ? a.x0 : b.x0, a.y0 < b.y0 ? a.y0 : b.y0,
                a.x1 > b.x1 ? a.x1 : b.x1, a.y1 > b.y1 ? a.y1 : b.y1};
  }
  static Rect intersect(const Rect& a, const Rect& b) {
    Rect r{a.x0 > b.x0 ? a.x0 : b.x0, a.y0 > b.y0 ? a.y0 : b.y0,
           a.x1 < b.x1 ? a.x1 : b.x1, a.y1 < b.y1 ? a.y1 : b.y1};
    if (r.empty()) return Rect{};
    return r;
  }
};

// Linear RGB color, each channel 0..1.
struct Color {
  float r = 0.0f;
  float g = 0.0f;
  float b = 0.0f;
};

inline Color colorFrom8(uint8_t r, uint8_t g, uint8_t b) {
  return Color{r / 255.0f, g / 255.0f, b / 255.0f};
}

inline uint16_t packRGB565(uint8_t r, uint8_t g, uint8_t b) {
  return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

inline void unpackRGB565(uint16_t c, uint8_t& r, uint8_t& g, uint8_t& b) {
  uint8_t r5 = (c >> 11) & 0x1F, g6 = (c >> 5) & 0x3F, b5 = c & 0x1F;
  r = static_cast<uint8_t>((r5 << 3) | (r5 >> 2));
  g = static_cast<uint8_t>((g6 << 2) | (g6 >> 4));
  b = static_cast<uint8_t>((b5 << 3) | (b5 >> 2));
}

// Per-channel max of two RGB565 colours, done on the packed fields. Equal to
// unpacking, taking the 8-bit max per channel and packing again (the 565
// expansion is monotonic), but a handful of instructions.
inline uint16_t maxRGB565(uint16_t a, uint16_t b) {
  const uint16_t r = (a & 0xF800u) > (b & 0xF800u) ? (a & 0xF800u) : (b & 0xF800u);
  const uint16_t g = (a & 0x07E0u) > (b & 0x07E0u) ? (a & 0x07E0u) : (b & 0x07E0u);
  const uint16_t bl = (a & 0x001Fu) > (b & 0x001Fu) ? (a & 0x001Fu) : (b & 0x001Fu);
  return static_cast<uint16_t>(r | g | bl);
}

inline uint8_t toByte(float v) {
  if (v <= 0.0f) return 0;
  if (v >= 1.0f) return 255;
  return static_cast<uint8_t>(v * 255.0f + 0.5f);
}

inline uint16_t toRGB565(const Color& c) {
  return packRGB565(toByte(c.r), toByte(c.g), toByte(c.b));
}

enum class Emotion : uint8_t {
  Neutral = 0,
  Happy,
  Sad,
  Angry,
  Tired,
  Surprised,
  Love,
  Suspicious,
  Wink,
  Asleep,  // internal: eyes closed while sleeping / booting
  Count
};

constexpr int kEmotionCount = static_cast<int>(Emotion::Count);
// Number of user-selectable emotions (Neutral..Wink).
constexpr int kPublicEmotionCount = 9;

const char* emotionName(Emotion e);
// Case-insensitive lookup of a public emotion name. Returns false if unknown.
bool emotionFromName(const char* name, Emotion& out);

enum class BehaviorState : uint8_t {
  Boot = 0,
  Awake,
  Idle,
  Reacting,
  EnteringSleep,  // eyes close after the sleep double tap
  Sleeping,       // closed, breathing eyes; display stays on
  Waking,
};

const char* behaviorStateName(BehaviorState s);

// The central sleep state (SLEEP_MODE.md). Boot/Awake/Idle/Reacting are all
// AWAKE here. Only a touchscreen double tap moves between AWAKE and sleep.
enum class SleepPhase : uint8_t { Awake = 0, EnteringSleep, Sleeping, Waking };
const char* sleepPhaseName(SleepPhase p);

// Raw touch sample in display pixel coordinates.
struct TouchSample {
  bool pressed = false;
  int16_t x = 0;
  int16_t y = 0;
};

}  // namespace re
