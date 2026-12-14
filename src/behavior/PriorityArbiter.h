// Priority arbitration between everything that wants to control the eyes.
//
// Each priority level owns one slot with two independent channels: an
// emotion request and a gaze request. The highest-priority active request
// in each channel wins. When a request expires or is cleared, the next lower
// request takes over automatically, so overrides are always clean.
#pragma once

#include <cstdint>

#include "../common/Types.h"

namespace re {

enum class Priority : uint8_t {
  SleepWake = 0,  // 1. sleep and wake transitions
  TouchFollow,    // 2. active touch following
  Gesture,        // 3. active gestures
  Debug,          // 4. explicit debug commands
  Reaction,       // 5. temporary autonomous reactions
  Idle,           // 6. idle behavior
  Baseline,       // 7. neutral baseline
  Count
};

constexpr int kPriorityCount = static_cast<int>(Priority::Count);
const char* priorityName(Priority p);

struct ReactionStep {
  Emotion emotion = Emotion::Neutral;
  float intensity = 1.0f;
  uint32_t durationMs = 0;
};

class PriorityArbiter {
 public:
  static constexpr int kMaxSteps = 12;
  static constexpr uint32_t kForever = 0;

  PriorityArbiter() { clearAll(); }

  void clearAll();
  void clear(Priority p);

  // durationMs = kForever keeps the request until cleared.
  // transitionMs < 0 uses the emotion preset's transition time.
  void setEmotion(Priority p, Emotion e, float intensity, uint32_t durationMs, uint32_t now,
                  const char* label, int transitionMs = -1);
  void playSequence(Priority p, const ReactionStep* steps, int count, uint32_t now,
                    const char* label);
  void clearEmotion(Priority p);

  // smoothTime <= 0 uses the engine default.
  void setGaze(Priority p, float gx, float gy, uint32_t durationMs, uint32_t now,
               const char* label, float smoothTime = 0.0f);
  void clearGaze(Priority p);

  // Expire requests and advance sequences.
  void update(uint32_t now);

  bool emotionActive(Priority p) const { return slots_[idx(p)].emoActive; }
  bool gazeActive(Priority p) const { return slots_[idx(p)].gazeActive; }
  bool sequenceRunning(Priority p) const { return slots_[idx(p)].seqLen > 0; }

  struct EmotionResult {
    Emotion emotion = Emotion::Neutral;
    float intensity = 1.0f;
    int transitionMs = -1;
    Priority source = Priority::Baseline;
    const char* label = "neutral";
  };
  struct GazeResult {
    Vec2 gaze;
    float smoothTime = 0.0f;
    Priority source = Priority::Baseline;
    const char* label = "center";
  };

  EmotionResult resolveEmotion() const;
  GazeResult resolveGaze() const;

 private:
  struct Slot {
    bool emoActive = false;
    Emotion emotion = Emotion::Neutral;
    float intensity = 1.0f;
    int transitionMs = -1;
    uint32_t emoUntil = 0;
    bool emoForever = true;
    const char* emoLabel = "";
    ReactionStep steps[kMaxSteps];
    int seqLen = 0;
    int seqIndex = 0;
    uint32_t stepStart = 0;

    bool gazeActive = false;
    Vec2 gaze;
    float smoothTime = 0.0f;
    uint32_t gazeUntil = 0;
    bool gazeForever = true;
    const char* gazeLabel = "";
  };

  static int idx(Priority p) { return static_cast<int>(p); }
  static bool reached(uint32_t now, uint32_t until) {
    return static_cast<int32_t>(now - until) >= 0;
  }

  Slot slots_[kPriorityCount];
};

}  // namespace re
