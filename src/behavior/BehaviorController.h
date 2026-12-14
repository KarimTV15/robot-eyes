// BehaviorController: non-blocking state machine that decides what the robot
// does (boot, awake, idle, reactions, drowsy, sleep, wake). It never renders;
// it only drives the EyesEngine through the PriorityArbiter.
#pragma once

#include <cstdint>

#include "../common/Random.h"
#include "../common/Types.h"
#include "../eyes/EyesEngine.h"
#include "../input/GestureRecognizer.h"
#include "IdleBehavior.h"
#include "PriorityArbiter.h"

namespace re {

class BehaviorController {
 public:
  BehaviorController(EyesEngine& engine, GestureRecognizer& gestures, Random& rng);

  // withBoot = true plays the boot sequence (eyes open slowly).
  void reset(uint32_t now, bool withBoot = true);

  void handleGesture(const GestureEvent& ev, uint32_t now);
  void update(uint32_t now);

  // Debug / console commands.
  void commandEmotion(Emotion e, uint32_t now);
  void commandLook(float gx, float gy, uint32_t now);
  void commandBlink(uint32_t now);
  void commandSleep(uint32_t now);
  void commandWake(uint32_t now);
  void commandDemo(uint32_t now);

  BehaviorState state() const { return state_; }
  uint32_t stateTimeMs(uint32_t now) const { return now - stateStartMs_; }
  uint32_t lastInteractionMs() const { return lastInteractionMs_; }
  // Counts as interaction (e.g. returning from another screen), so the
  // robot does not fall asleep right away.
  void noteInteraction(uint32_t now) { lastInteractionMs_ = now; }
  bool isAwake() const { return awakeFamily(); }
  float backlightLevel() const { return backlight_; }
  bool isDemoRunning() const { return arb_.sequenceRunning(Priority::Debug) && demo_; }
  // True when nothing visible changes except slow Zzz: render at low FPS.
  bool wantsLowFrameRate() const;
  // Short description of what is animating right now (debug overlay).
  const char* animationLabel() const;
  const PriorityArbiter& arbiter() const { return arb_; }
  const IdleBehavior& idle() const { return idle_; }

 private:
  void enter(BehaviorState s, uint32_t now);
  bool awakeFamily() const {
    return state_ == BehaviorState::Awake || state_ == BehaviorState::Idle ||
           state_ == BehaviorState::Reacting;
  }
  void applyToEngine();
  void updateBacklight(uint32_t dtMs);
  void wakeFromDrowsy(uint32_t now);

  EyesEngine& engine_;
  GestureRecognizer& gestures_;
  Random& rng_;
  PriorityArbiter arb_;
  IdleBehavior idle_;

  BehaviorState state_ = BehaviorState::Boot;
  uint32_t stateStartMs_ = 0;
  bool lastTapHappy_ = false;
  uint32_t lastInteractionMs_ = 0;
  uint32_t lastUpdateMs_ = 0;
  bool bootOpened_ = false;
  bool sleepSettled_ = false;
  int wakeStage_ = 0;
  bool demo_ = false;

  float backlight_ = 0.0f;
  float backlightTarget_ = 0.0f;
  float backlightRatePerMs_ = 0.001f;

  const char* emotionLabel_ = "neutral";
  const char* gazeLabel_ = "center";
  bool emotionFromHigh_ = false;
  bool gazeFromHigh_ = false;
};

}  // namespace re
