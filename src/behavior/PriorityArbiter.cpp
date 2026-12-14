#include "PriorityArbiter.h"

namespace re {

const char* priorityName(Priority p) {
  switch (p) {
    case Priority::SleepWake: return "sleepwake";
    case Priority::TouchFollow: return "follow";
    case Priority::Gesture: return "gesture";
    case Priority::Debug: return "debug";
    case Priority::Reaction: return "reaction";
    case Priority::Idle: return "idle";
    case Priority::Baseline: return "baseline";
    case Priority::Count: break;
  }
  return "?";
}

void PriorityArbiter::clearAll() {
  for (int i = 0; i < kPriorityCount; ++i) slots_[i] = Slot{};
}

void PriorityArbiter::clear(Priority p) { slots_[idx(p)] = Slot{}; }

void PriorityArbiter::setEmotion(Priority p, Emotion e, float intensity, uint32_t durationMs,
                                 uint32_t now, const char* label, int transitionMs) {
  Slot& s = slots_[idx(p)];
  s.emoActive = true;
  s.emotion = e;
  s.intensity = intensity;
  s.transitionMs = transitionMs;
  s.emoForever = durationMs == kForever;
  s.emoUntil = now + durationMs;
  s.emoLabel = label ? label : "";
  s.seqLen = 0;
  s.seqIndex = 0;
}

void PriorityArbiter::playSequence(Priority p, const ReactionStep* steps, int count, uint32_t now,
                                   const char* label) {
  Slot& s = slots_[idx(p)];
  if (count <= 0 || !steps) {
    clearEmotion(p);
    return;
  }
  if (count > kMaxSteps) count = kMaxSteps;
  for (int i = 0; i < count; ++i) s.steps[i] = steps[i];
  s.seqLen = count;
  s.seqIndex = 0;
  s.stepStart = now;
  s.emoActive = true;
  s.emotion = steps[0].emotion;
  s.intensity = steps[0].intensity;
  s.transitionMs = -1;
  s.emoForever = true;  // the sequence itself decides when it ends
  s.emoLabel = label ? label : "";
}

void PriorityArbiter::clearEmotion(Priority p) {
  Slot& s = slots_[idx(p)];
  s.emoActive = false;
  s.seqLen = 0;
  s.seqIndex = 0;
}

void PriorityArbiter::setGaze(Priority p, float gx, float gy, uint32_t durationMs, uint32_t now,
                              const char* label, float smoothTime) {
  Slot& s = slots_[idx(p)];
  s.gazeActive = true;
  s.gaze = Vec2{gx, gy};
  s.smoothTime = smoothTime;
  s.gazeForever = durationMs == kForever;
  s.gazeUntil = now + durationMs;
  s.gazeLabel = label ? label : "";
}

void PriorityArbiter::clearGaze(Priority p) { slots_[idx(p)].gazeActive = false; }

void PriorityArbiter::update(uint32_t now) {
  for (int i = 0; i < kPriorityCount; ++i) {
    Slot& s = slots_[i];
    if (s.emoActive && s.seqLen > 0) {
      // Advance through finished steps (a long stall may finish several).
      while (s.seqIndex < s.seqLen &&
             reached(now, s.stepStart + s.steps[s.seqIndex].durationMs)) {
        s.stepStart += s.steps[s.seqIndex].durationMs;
        ++s.seqIndex;
      }
      if (s.seqIndex >= s.seqLen) {
        s.emoActive = false;
        s.seqLen = 0;
        s.seqIndex = 0;
      } else {
        s.emotion = s.steps[s.seqIndex].emotion;
        s.intensity = s.steps[s.seqIndex].intensity;
      }
    } else if (s.emoActive && !s.emoForever && reached(now, s.emoUntil)) {
      s.emoActive = false;
    }
    if (s.gazeActive && !s.gazeForever && reached(now, s.gazeUntil)) s.gazeActive = false;
  }
}

PriorityArbiter::EmotionResult PriorityArbiter::resolveEmotion() const {
  EmotionResult r;
  for (int i = 0; i < kPriorityCount; ++i) {
    const Slot& s = slots_[i];
    if (!s.emoActive) continue;
    r.emotion = s.emotion;
    r.intensity = s.intensity;
    r.transitionMs = s.transitionMs;
    r.source = static_cast<Priority>(i);
    r.label = s.emoLabel;
    return r;
  }
  return r;
}

PriorityArbiter::GazeResult PriorityArbiter::resolveGaze() const {
  GazeResult r;
  for (int i = 0; i < kPriorityCount; ++i) {
    const Slot& s = slots_[i];
    if (!s.gazeActive) continue;
    r.gaze = s.gaze;
    r.smoothTime = s.smoothTime;
    r.source = static_cast<Priority>(i);
    r.label = s.gazeLabel;
    return r;
  }
  return r;
}

}  // namespace re
