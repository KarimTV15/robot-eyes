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

 private:
  Action pickAction();
  void perform(Action a, uint32_t now, PriorityArbiter& arb, uint32_t& busyMs);

  Random& rng_;
  EyesEngine& engine_;
  bool running_ = false;
  uint32_t nextActionMs_ = 0;
  Action history_[3] = {Action::Count, Action::Count, Action::Count};
  int lastDir_ = -1;
  uint32_t actionCount_ = 0;
};

}  // namespace re
