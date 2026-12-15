// BehaviorController: non-blocking state machine that decides what the robot
// does (boot, awake, idle, reactions, sleep, wake). It never renders; it only
// drives the EyesEngine through the PriorityArbiter.
//
// Sleep is manual only: a double tap (exactly two taps) puts the robot to
// sleep and a second double tap wakes it. Nothing else changes the sleep
// state - no inactivity, no music, no BLE event (SLEEP_MODE.md). The console
// 'sleep'/'wake' commands remain as explicit developer commands.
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
  // Plays one idle animation now (developer). False while asleep.
  bool commandAnim(IdleBehavior::Action a, uint32_t now);

  // Drink reminder (DrinkReminder): the eyes notice the glass ("oh!"),
  // watch it fill up, and smile while the robot drinks after the tap.
  // Both are no-ops while not awake.
  void drinkReminderStart(uint32_t now);
  void drinkCelebrate(uint32_t now);

  BehaviorState state() const { return state_; }
  SleepPhase sleepPhase() const;
  // Number of sleep entries / wake-ups since reset (tests, soak).
  uint32_t sleepCount() const { return sleepCount_; }
  uint32_t wakeCount() const { return wakeCount_; }
  uint32_t stateTimeMs(uint32_t now) const { return now - stateStartMs_; }
  uint32_t lastInteractionMs() const { return lastInteractionMs_; }
  // Counts as interaction (e.g. returning from another screen); only used
  // for the AWAKE -> IDLE delay, never for sleep.
  void noteInteraction(uint32_t now) { lastInteractionMs_ = now; }
  bool isAwake() const { return awakeFamily(); }
  float backlightLevel() const { return backlight_; }
  bool isDemoRunning() const { return arb_.sequenceRunning(Priority::Debug) && demo_; }
  // True while fully asleep: only slow breathing and Zzz move, so the screen
  // renders at a reduced (still animated) frame rate.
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
  void goToSleep(uint32_t now);
  void wakeUp(uint32_t now);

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
  int wakeStage_ = 0;
  bool demo_ = false;
  uint32_t sleepCount_ = 0;
  uint32_t wakeCount_ = 0;

  float backlight_ = 0.0f;
  float backlightTarget_ = 0.0f;
  float backlightRatePerMs_ = 0.001f;

  const char* emotionLabel_ = "neutral";
  const char* gazeLabel_ = "center";
  bool emotionFromHigh_ = false;
  bool gazeFromHigh_ = false;
};

}  // namespace re
