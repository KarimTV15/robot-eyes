// Emotion presets and smooth, interruptible morphing between them.
#pragma once

#include <cstdint>

#include "../common/Easing.h"
#include "../common/Types.h"
#include "EyeShape.h"

namespace re {

struct EmotionPreset {
  FaceParams face;
  uint32_t transitionMs = 0;
  ease::Curve curve = ease::Curve::InOutCubic;
};

// Returns the configured preset for an emotion (built from config.h values).
const EmotionPreset& emotionPreset(Emotion e);

// Preset blended with neutral by intensity (0 = neutral, 1 = full emotion).
FaceParams emotionFace(Emotion e, float intensity);

class EmotionSystem {
 public:
  EmotionSystem();

  // Start a transition to the given emotion. The transition always starts from
  // the currently displayed (possibly mid-transition) parameters, so retargeting
  // never causes a jump. durationMs < 0 uses the preset duration.
  void setTarget(Emotion e, float intensity = 1.0f, int durationMs = -1);
  // Jump immediately (used for boot / reset).
  void snapTo(Emotion e, float intensity = 1.0f);

  void update(uint32_t dtMs);

  const FaceParams& current() const { return current_; }
  Emotion target() const { return target_; }
  float targetIntensity() const { return intensity_; }
  bool isTransitioning() const { return elapsed_ < duration_; }
  // Progress of the current transition 0..1.
  float progress() const;

 private:
  FaceParams from_;
  FaceParams to_;
  FaceParams current_;
  Emotion target_ = Emotion::Neutral;
  float intensity_ = 1.0f;
  uint32_t elapsed_ = 0;
  uint32_t duration_ = 0;
  ease::Curve curve_ = ease::Curve::InOutCubic;
};

}  // namespace re
