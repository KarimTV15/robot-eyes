#include "Types.h"

namespace re {

namespace {

const char* const kEmotionNames[kEmotionCount] = {
    "neutral", "happy", "sad", "angry", "tired",
    "surprised", "love", "suspicious", "wink", "asleep"};

char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

bool equalsIgnoreCase(const char* a, const char* b) {
  while (*a && *b) {
    if (lower(*a) != lower(*b)) return false;
    ++a;
    ++b;
  }
  return *a == '\0' && *b == '\0';
}

}  // namespace

const char* emotionName(Emotion e) {
  int i = static_cast<int>(e);
  if (i < 0 || i >= kEmotionCount) return "unknown";
  return kEmotionNames[i];
}

bool emotionFromName(const char* name, Emotion& out) {
  if (!name) return false;
  for (int i = 0; i < kPublicEmotionCount; ++i) {
    if (equalsIgnoreCase(name, kEmotionNames[i])) {
      out = static_cast<Emotion>(i);
      return true;
    }
  }
  return false;
}

const char* sleepPhaseName(SleepPhase p) {
  switch (p) {
    case SleepPhase::Awake: return "AWAKE";
    case SleepPhase::EnteringSleep: return "ENTERING_SLEEP";
    case SleepPhase::Sleeping: return "SLEEPING";
    case SleepPhase::Waking: return "WAKING";
  }
  return "UNKNOWN";
}

const char* behaviorStateName(BehaviorState s) {
  switch (s) {
    case BehaviorState::Boot: return "BOOT";
    case BehaviorState::Awake: return "AWAKE";
    case BehaviorState::Idle: return "IDLE";
    case BehaviorState::Reacting: return "REACTING";
    case BehaviorState::EnteringSleep: return "ENTERING_SLEEP";
    case BehaviorState::Sleeping: return "SLEEPING";
    case BehaviorState::Waking: return "WAKING";
  }
  return "UNKNOWN";
}

}  // namespace re
