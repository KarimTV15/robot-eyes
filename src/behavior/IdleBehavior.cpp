#include "IdleBehavior.h"

#include "config.h"

namespace re {

namespace {

// 8 look directions (no center), normalized-ish.
const float kDirs[8][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1},
                           {-0.75f, -0.75f}, {0.75f, -0.75f}, {-0.75f, 0.75f}, {0.75f, 0.75f}};

// Calm actions dominate; the expressive ones are rarer and have cooldowns,
// so the robot feels spontaneous without fidgeting.
const float kBaseWeights[static_cast<int>(IdleBehavior::Action::Count)] = {
    34.0f,  // LookAround
    12.0f,  // LookCenter
    9.0f,   // DoubleBlink
    6.0f,   // HappyGlance
    8.0f,   // CuriousLook
    4.0f,   // SuspiciousGlance
    8.0f,   // CuriousScan
    5.0f,   // HappyBounce
    4.0f,   // SleepyMoment
    8.0f,   // LookAtUser
    3.0f,   // PlayfulWink
    2.0f,   // SurpriseWiden
    2.5f,   // EyeRoll
    3.0f,   // ExcitedWiggle
    4.0f,   // Daydream
    3.0f,   // ShySmile
};

// Minimum time between two uses of the same action (0 = only the
// no-immediate-repeat rule).
const uint32_t kCooldownMs[static_cast<int>(IdleBehavior::Action::Count)] = {
    0, 0, 6000, 12000, 8000, 15000, 12000, 20000, 30000, 10000, 25000, 30000, 40000, 25000, 20000, 25000,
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
    case Action::CuriousScan: return "scan";
    case Action::HappyBounce: return "bounce";
    case Action::SleepyMoment: return "sleepy";
    case Action::LookAtUser: return "user";
    case Action::PlayfulWink: return "wink";
    case Action::SurpriseWiden: return "widen";
    case Action::EyeRoll: return "eyeroll";
    case Action::ExcitedWiggle: return "wiggle";
    case Action::Daydream: return "daydream";
    case Action::ShySmile: return "shy";
    case Action::Count: break;
  }
  return "none";
}

bool IdleBehavior::actionFromName(const char* name, Action& out) {
  if (!name) return false;
  for (int i = 0; i < static_cast<int>(Action::Count); ++i) {
    const char* n = actionName(static_cast<Action>(i));
    const char* a = name;
    const char* b = n;
    while (*a && *b && ((*a | 0x20) == *b)) ++a, ++b;
    if (!*a && !*b) {
      out = static_cast<Action>(i);
      return true;
    }
  }
  return false;
}

void IdleBehavior::play(Action a, uint32_t now, PriorityArbiter& arb) {
  if (a == Action::Count) return;
  uint32_t busy = 0;
  perform(a, now, arb, busy);
  if (running_) nextActionMs_ = now + busy + cfg::kIdleActionGapMinMs;
}

void IdleBehavior::start(uint32_t now) {
  if (running_) return;
  running_ = true;
  nextActionMs_ = now + rng_.rangeU32(cfg::kIdleActionGapMinMs / 2, cfg::kIdleActionGapMaxMs / 2);
}

void IdleBehavior::stop(PriorityArbiter& arb) {
  if (!running_) return;
  running_ = false;
  stepCount_ = stepPos_ = 0;  // an interrupted animation is not resumed
  arb.clear(Priority::Idle);
}

IdleBehavior::Action IdleBehavior::pickAction(uint32_t now) {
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
    if (kCooldownMs[i] && lastUsedMs_[i] && now - lastUsedMs_[i] < kCooldownMs[i]) w = 0.0f;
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

void IdleBehavior::addGaze(uint16_t at, uint16_t hold, float gx, float gy, float smooth) {
  if (stepCount_ >= kMaxSteps) return;
  Step& s = steps_[stepCount_++];
  s = Step{};
  s.kind = Step::Gaze;
  s.atMs = at;
  s.holdMs = hold;
  s.gx = gx;
  s.gy = gy;
  s.smooth = smooth;
}

void IdleBehavior::addFeel(uint16_t at, uint16_t hold, Emotion e, float intensity) {
  if (stepCount_ >= kMaxSteps) return;
  Step& s = steps_[stepCount_++];
  s = Step{};
  s.kind = Step::Feel;
  s.atMs = at;
  s.holdMs = hold;
  s.emotion = e;
  s.intensity = intensity;
}

void IdleBehavior::addBlink(uint16_t at) {
  if (stepCount_ >= kMaxSteps) return;
  Step& s = steps_[stepCount_++];
  s = Step{};
  s.kind = Step::Blink;
  s.atMs = at;
}

void IdleBehavior::runSteps(uint32_t now, PriorityArbiter& arb) {
  while (stepPos_ < stepCount_ && now - stepsStartMs_ >= steps_[stepPos_].atMs) {
    const Step& s = steps_[stepPos_++];
    switch (s.kind) {
      case Step::Gaze:
        arb.setGaze(Priority::Idle, s.gx, s.gy, s.holdMs, now, "idle:anim", s.smooth);
        break;
      case Step::Feel:
        arb.setEmotion(Priority::Idle, s.emotion, s.intensity, s.holdMs, now, "idle:anim");
        break;
      case Step::Blink:
        if (!engine_.isBlinking()) engine_.blink(false);
        break;
    }
  }
}

void IdleBehavior::perform(Action a, uint32_t now, PriorityArbiter& arb, uint32_t& busyMs) {
  busyMs = 0;
  stepCount_ = stepPos_ = 0;
  stepsStartMs_ = now;
  switch (a) {
    case Action::LookAround: {
      int d = rng_.rangeInt(0, 7);
      if (d == lastDir_) d = (d + rng_.rangeInt(1, 7)) % 8;
      lastDir_ = d;
      float mag = rng_.range(0.55f, 1.0f);
      float gx = kDirs[d][0] * mag + rng_.range(-0.1f, 0.1f);
      float gy = kDirs[d][1] * mag + rng_.range(-0.1f, 0.1f);
      busyMs = rng_.rangeU32(cfg::kIdleLookHoldMinMs, cfg::kIdleLookHoldMaxMs);
      if (rng_.chance(0.3f)) {
        // Anticipation: a tiny counter-move before the real look.
        addGaze(0, 160, -gx * 0.12f, -gy * 0.12f, 0.06f);
        addGaze(140, static_cast<uint16_t>(busyMs), gx, gy);
        busyMs += 140;
      } else {
        arb.setGaze(Priority::Idle, gx, gy, busyMs, now, "idle:look");
      }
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
    case Action::CuriousScan: {
      const float s = rng_.chance(0.5f) ? 1.0f : -1.0f;  // which side first
      const float y = rng_.range(-0.25f, 0.1f);
      const uint16_t hold = static_cast<uint16_t>(rng_.rangeU32(550, 900));
      addFeel(0, 2600, Emotion::Surprised, 0.25f);
      addGaze(0, hold + 200, -0.85f * s, y);
      addGaze(hold + 150, hold + 200, 0.85f * s, y);
      uint16_t t = static_cast<uint16_t>(2 * hold + 300);
      if (rng_.chance(0.35f)) {  // a second, quicker look back
        addGaze(t, 500, -0.6f * s, y);
        t += 450;
      }
      addGaze(t, 600, 0.0f, 0.0f);
      busyMs = t + 600u;
      break;
    }
    case Action::HappyBounce:
      addFeel(0, 1500, Emotion::Happy, 1.0f);
      addGaze(60, 200, 0.0f, -0.28f, 0.045f);  // hop up...
      addGaze(220, 200, 0.0f, 0.06f, 0.045f);  // ...land...
      addGaze(380, 200, 0.0f, -0.16f, 0.045f); // ...a smaller hop
      addGaze(540, 900, 0.0f, 0.0f, 0.06f);
      busyMs = 1500;
      break;
    case Action::SleepyMoment:
      addFeel(0, 2400, Emotion::Tired, 0.75f);
      addGaze(0, 2400, rng_.range(-0.2f, 0.2f), 0.35f, 0.4f);
      addBlink(1100);
      addFeel(2300, 500, Emotion::Surprised, 0.3f);  // "oh, I'm awake"
      busyMs = 2800;
      break;
    case Action::LookAtUser:
      lastDir_ = -1;
      addGaze(0, 1500, 0.0f, -0.05f, 0.08f);
      addFeel(120, 1300, Emotion::Surprised, 0.2f);
      addBlink(900);
      busyMs = 1500;
      break;
    case Action::PlayfulWink:
      addGaze(0, 900, rng_.chance(0.5f) ? 0.3f : -0.3f, -0.1f);
      addFeel(100, 650, Emotion::Wink, 1.0f);
      addFeel(750, 500, Emotion::Happy, 0.7f);
      busyMs = 1250;
      break;
    case Action::SurpriseWiden:
      addFeel(0, 700, Emotion::Surprised, 1.0f);
      addGaze(0, 700, 0.0f, -0.1f, 0.05f);
      busyMs = 900;
      break;
    case Action::EyeRoll: {
      // Up and around in one smooth sweep, lids a little heavy, then a blink.
      const float s = rng_.chance(0.5f) ? 1.0f : -1.0f;
      addFeel(0, 1700, Emotion::Tired, 0.35f);
      addGaze(0, 260, -0.7f * s, -0.45f, 0.07f);
      addGaze(180, 260, -0.2f * s, -0.9f, 0.07f);
      addGaze(360, 260, 0.45f * s, -0.8f, 0.07f);
      addGaze(540, 300, 0.8f * s, -0.3f, 0.07f);
      addGaze(800, 700, 0.0f, 0.0f, 0.1f);
      addBlink(1150);
      busyMs = 1700;
      break;
    }
    case Action::ExcitedWiggle: {
      // ^^ and a quick little dance: left, right, left, right, settle.
      addFeel(0, 1500, Emotion::Happy, 1.0f);
      const float amp = rng_.range(0.22f, 0.32f);
      addGaze(40, 140, -amp, -0.08f, 0.035f);
      addGaze(180, 140, amp, -0.08f, 0.035f);
      addGaze(320, 140, -amp * 0.8f, -0.05f, 0.035f);
      addGaze(460, 140, amp * 0.6f, -0.03f, 0.035f);
      addGaze(600, 800, 0.0f, 0.0f, 0.06f);
      busyMs = 1500;
      break;
    }
    case Action::Daydream: {
      // Slow drift up into the distance, a long still moment, then "oh!".
      const float x = rng_.range(0.35f, 0.65f) * (rng_.chance(0.5f) ? 1.0f : -1.0f);
      addGaze(0, 2500, x, -0.75f, 0.5f);
      addFeel(200, 2300, Emotion::Neutral, 1.0f);
      addBlink(1600);
      addFeel(2400, 500, Emotion::Surprised, 0.45f);
      addGaze(2400, 600, 0.0f, -0.05f, 0.06f);
      busyMs = 3000;
      break;
    }
    case Action::ShySmile: {
      // Looks away and down, then back at you with a soft smile.
      const float s = rng_.chance(0.5f) ? 1.0f : -1.0f;
      addGaze(0, 900, 0.6f * s, 0.55f, 0.15f);
      addFeel(0, 900, Emotion::Happy, 0.45f);
      addGaze(900, 1000, 0.0f, -0.05f, 0.08f);
      addFeel(900, 1000, Emotion::Happy, 0.9f);
      busyMs = 1900;
      break;
    }
    case Action::Count: break;
  }
  runSteps(now, arb);  // the first steps start right away
}

void IdleBehavior::update(uint32_t now, PriorityArbiter& arb) {
  if (!running_) return;
  runSteps(now, arb);
  if (static_cast<int32_t>(now - nextActionMs_) < 0) return;
  Action a = pickAction(now);
  lastUsedMs_[static_cast<int>(a)] = now ? now : 1;
  uint32_t busy = 0;
  perform(a, now, arb, busy);
  history_[2] = history_[1];
  history_[1] = history_[0];
  history_[0] = a;
  ++actionCount_;
  nextActionMs_ = now + busy + rng_.rangeU32(cfg::kIdleActionGapMinMs, cfg::kIdleActionGapMaxMs);
}

}  // namespace re
