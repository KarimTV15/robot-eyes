#include "IdleBehavior.h"

#include "config.h"

namespace re {

namespace {

// 8 look directions (no center), normalized-ish.
const float kDirs[8][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1},
                           {-0.75f, -0.75f}, {0.75f, -0.75f}, {-0.75f, 0.75f}, {0.75f, 0.75f}};

const float kBaseWeights[static_cast<int>(IdleBehavior::Action::Count)] = {
    40.0f,  // LookAround
    16.0f,  // LookCenter
    10.0f,  // DoubleBlink
    9.0f,   // HappyGlance
    12.0f,  // CuriousLook
    5.0f,   // SuspiciousGlance
};

}  // namespace

const char* IdleBehavior::actionName(Action a) {
  switch (a) {
    case Action::LookAround: return "look";
    case Action::LookCenter: return "center";
    case Action::DoubleBlink: return "doubleblink";
    case Action::HappyGlance: return "happy";
    case Action::CuriousLook: return "curious";
    case Action::SuspiciousGlance: return "suspicious";
    case Action::Count: break;
  }
  return "none";
}

void IdleBehavior::start(uint32_t now) {
  if (running_) return;
  running_ = true;
  nextActionMs_ = now + rng_.rangeU32(cfg::kIdleActionGapMinMs / 2, cfg::kIdleActionGapMaxMs / 2);
}

void IdleBehavior::stop(PriorityArbiter& arb) {
  if (!running_) return;
  running_ = false;
  arb.clear(Priority::Idle);
}

IdleBehavior::Action IdleBehavior::pickAction() {
  float weights[static_cast<int>(Action::Count)];
  float total = 0.0f;
  for (int i = 0; i < static_cast<int>(Action::Count); ++i) {
    float w = kBaseWeights[i];
    Action a = static_cast<Action>(i);
    // Anti-repetition: never the same expression twice in a row, and fewer
    // repeats of anything used recently. Looking around may repeat (with a
    // different direction) but less often.
    if (history_[0] == a) w *= (a == Action::LookAround) ? 0.45f : 0.0f;
    else if (history_[1] == a || history_[2] == a) w *= 0.5f;
    weights[i] = w;
    total += w;
  }
  float r = rng_.next01() * total;
  for (int i = 0; i < static_cast<int>(Action::Count); ++i) {
    if (r < weights[i]) return static_cast<Action>(i);
    r -= weights[i];
  }
  return Action::LookAround;
}

void IdleBehavior::perform(Action a, uint32_t now, PriorityArbiter& arb, uint32_t& busyMs) {
  busyMs = 0;
  switch (a) {
    case Action::LookAround: {
      int d = rng_.rangeInt(0, 7);
      if (d == lastDir_) d = (d + rng_.rangeInt(1, 7)) % 8;
      lastDir_ = d;
      float mag = rng_.range(0.55f, 1.0f);
      float gx = kDirs[d][0] * mag + rng_.range(-0.1f, 0.1f);
      float gy = kDirs[d][1] * mag + rng_.range(-0.1f, 0.1f);
      busyMs = rng_.rangeU32(cfg::kIdleLookHoldMinMs, cfg::kIdleLookHoldMaxMs);
      arb.setGaze(Priority::Idle, gx, gy, busyMs, now, "idle:look");
      break;
    }
    case Action::LookCenter: {
      lastDir_ = -1;
      busyMs = rng_.rangeU32(cfg::kIdleLookHoldMinMs, cfg::kIdleLookHoldMaxMs);
      arb.setGaze(Priority::Idle, rng_.range(-0.08f, 0.08f), rng_.range(-0.06f, 0.06f), busyMs,
                  now, "idle:center");
      break;
    }
    case Action::DoubleBlink:
      engine_.blink(true);
      busyMs = 400;
      break;
    case Action::HappyGlance:
      busyMs = cfg::kIdleExpressionMs;
      arb.setEmotion(Priority::Idle, Emotion::Happy, 1.0f, busyMs, now, "idle:happy");
      break;
    case Action::CuriousLook: {
      int d = rng_.chance(0.5f) ? 0 : 1;
      if (rng_.chance(0.35f)) d = rng_.chance(0.5f) ? 4 : 5;
      lastDir_ = d;
      busyMs = cfg::kIdleExpressionMs;
      arb.setGaze(Priority::Idle, kDirs[d][0] * 0.8f, kDirs[d][1] * 0.8f, busyMs, now,
                  "idle:curious");
      arb.setEmotion(Priority::Idle, Emotion::Surprised, 0.35f, busyMs, now, "idle:curious");
      break;
    }
    case Action::SuspiciousGlance:
      busyMs = cfg::kIdleExpressionMs + 200;
      arb.setEmotion(Priority::Idle, Emotion::Suspicious, 0.85f, busyMs, now, "idle:suspicious");
      break;
    case Action::Count: break;
  }
}

void IdleBehavior::update(uint32_t now, PriorityArbiter& arb) {
  if (!running_) return;
  if (static_cast<int32_t>(now - nextActionMs_) < 0) return;
  Action a = pickAction();
  uint32_t busy = 0;
  perform(a, now, arb, busy);
  history_[2] = history_[1];
  history_[1] = history_[0];
  history_[0] = a;
  ++actionCount_;
  nextActionMs_ = now + busy + rng_.rangeU32(cfg::kIdleActionGapMinMs, cfg::kIdleActionGapMaxMs);
}

}  // namespace re
