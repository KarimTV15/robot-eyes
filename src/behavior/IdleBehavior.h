// Autonomous idle behavior: looking around, glances, small expressions.
// Writes only into the Idle priority slot, so anything else overrides it.
#pragma once

#include <cstdint>

#include "../common/Random.h"
#include "../eyes/EyesEngine.h"
#include "PriorityArbiter.h"

namespace re {

class IdleBehavior {
 public:
  enum class Action : uint8_t {
    LookAround = 0,
    LookCenter,
    DoubleBlink,
    HappyGlance,
    CuriousLook,
    SuspiciousGlance,
    CuriousScan,    // left, pause, right, (again), back to the middle
    HappyBounce,    // excited ^^ with a small hop
    SleepyMoment,   // heavy lids, a slow blink, waking up again
    LookAtUser,     // looks straight out, eyes a little wider
    PlayfulWink,
    SurpriseWiden,  // quick widen, short hold, back
    EyeRoll,        // playful "oh well": up and around, a little tired
    ExcitedWiggle,  // happy, quick little side-to-side dance
    Daydream,       // looks up into the distance, then snaps back
    ShySmile,       // glances down to the side, then a happy look at you
    Count
  };

  IdleBehavior(Random& rng, EyesEngine& engine) : rng_(rng), engine_(engine) {}

  void start(uint32_t now);
  void stop(PriorityArbiter& arb);
  bool running() const { return running_; }
  void update(uint32_t now, PriorityArbiter& arb);

  Action lastAction() const { return history_[0]; }
  uint32_t actionCount() const { return actionCount_; }
  static const char* actionName(Action a);
  // Looks an action up by its name ("wiggle", "eyeroll", ...). Developer command.
  static bool actionFromName(const char* name, Action& out);
  // Plays one action now (developer command 'anim'); the idle timer continues after it.
  void play(Action a, uint32_t now, PriorityArbiter& arb);

 private:
  // One step of a multi-step idle animation, relative to its start.
  struct Step {
    enum Kind : uint8_t { Gaze, Feel, Blink } kind = Gaze;
    uint16_t atMs = 0;
    uint16_t holdMs = 0;  // how long the request lasts
    float gx = 0, gy = 0;
    float smooth = 0;     // gaze smooth time (0 = engine default)
    Emotion emotion = Emotion::Neutral;
    float intensity = 1.0f;
  };
  static constexpr int kMaxSteps = 10;

  Action pickAction(uint32_t now);
  void addGaze(uint16_t at, uint16_t hold, float gx, float gy, float smooth = 0.0f);
  void addFeel(uint16_t at, uint16_t hold, Emotion e, float intensity);
  void addBlink(uint16_t at);
  void runSteps(uint32_t now, PriorityArbiter& arb);
  void perform(Action a, uint32_t now, PriorityArbiter& arb, uint32_t& busyMs);

  Random& rng_;
  EyesEngine& engine_;
  bool running_ = false;
  uint32_t nextActionMs_ = 0;
  Action history_[3] = {Action::Count, Action::Count, Action::Count};
  int lastDir_ = -1;
  uint32_t actionCount_ = 0;
  uint32_t lastUsedMs_[static_cast<int>(Action::Count)] = {};
  Step steps_[kMaxSteps];
  int stepCount_ = 0;
  int stepPos_ = 0;
  uint32_t stepsStartMs_ = 0;
};

}  // namespace re
