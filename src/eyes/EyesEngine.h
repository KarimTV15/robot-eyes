// EyesEngine: owns the animated state of the eyes (emotion morph, gaze,
// blinking, micro-movements, breathing, Zzz) and resolves it into a
// FrameState that the EyeRenderer draws. It does not decide *what* the robot
// does; that is the BehaviorController's job.
#pragma once

#include <cstdint>

#include "../common/Easing.h"
#include "../common/Random.h"
#include "../common/Types.h"
#include "EmotionSystem.h"
#include "EyeShape.h"

namespace re {

class EyesEngine {
 public:
  explicit EyesEngine(Random& rng);

  void reset(Emotion initial = Emotion::Neutral);

  // Emotion morph target. Retargeting mid-transition is smooth.
  // transitionMs < 0 uses the preset's own transition time.
  void setEmotion(Emotion e, float intensity = 1.0f, int transitionMs = -1);
  Emotion emotion() const { return emotions_.target(); }
  const EmotionSystem& emotions() const { return emotions_; }

  // Gaze target in normalized units (-1..1 per axis, +x right, +y down).
  void setGazeTarget(float gx, float gy);
  Vec2 gazeTarget() const { return gazeTarget_; }
  Vec2 gaze() const { return Vec2{gazeX_.value, gazeY_.value}; }
  // Base smooth time for gaze movement (seconds); emotion speed scales it.
  void setGazeSmoothTime(float seconds) { gazeSmoothTime_ = seconds; }

  // Blinking. A blink never resets the emotion or the gaze.
  void blink(bool doubleBlink = false);
  void setAutoBlink(bool on) { autoBlink_ = on; }
  bool isBlinking() const { return blinkPhase_ != BlinkPhase::Open; }
  float blinkAmount() const { return blinkAmount_; }
  uint32_t blinkCount() const { return blinkCount_; }

  void setMicroMovements(bool on) { microEnabled_ = on; }
  void setZzz(bool on) { zzzTarget_ = on ? 1.0f : 0.0f; }
  // Slow breathing of the closed eyes while asleep (fades in and out).
  void setSleepBreathing(bool on) { sleepBreathTarget_ = on ? 1.0f : 0.0f; }
  float sleepBreathLevel() const { return sleepBreath_.value; }
  float zzzLevel() const { return zzz_.value; }

  void update(uint32_t dtMs);

  // Resolve everything into screen-space eye frames, clamped so that the
  // eyes (including glow) stay inside the safe circle.
  FrameState computeFrame() const;

  // Last gaze clamp factor applied by computeFrame (1 = unclamped).
  float lastClampFactor() const { return lastClamp_; }

 private:
  enum class BlinkPhase : uint8_t { Open, Closing, Closed, Opening, Gap };

  void scheduleNextBlink();
  void updateBlink(uint32_t dtMs, float blinkRate);
  void buildEye(int index, const EyeParams& p, float offX, float offY, float shrink,
                float gx, EyeFrame& out) const;

  Random& rng_;
  EmotionSystem emotions_;

  Vec2 gazeTarget_;
  ease::SmoothDamp gazeX_, gazeY_;
  float gazeSmoothTime_;

  Vec2 microTarget_;
  ease::SmoothDamp microX_, microY_;
  int32_t microTimerMs_ = 0;
  bool microEnabled_ = true;

  BlinkPhase blinkPhase_ = BlinkPhase::Open;
  uint32_t blinkPhaseMs_ = 0;
  float blinkCountdownMs_ = 3000.0f;
  bool blinkPendingDouble_ = false;
  bool autoBlink_ = true;
  float blinkAmount_ = 0.0f;
  uint32_t blinkCount_ = 0;

  float zzzTarget_ = 0.0f;
  ease::SmoothDamp zzz_;
  float sleepBreathTarget_ = 0.0f;
  ease::SmoothDamp sleepBreath_;

  uint32_t timeMs_ = 0;
  mutable float lastClamp_ = 1.0f;
};

}  // namespace re
