// Application / runtime settings shared by all targets.
#pragma once

#include <cstdint>

#define ROBOT_EYES_VERSION "0.6.0"

namespace cfg {

constexpr uint32_t kTargetFps = 60;
constexpr uint32_t kSleepFps = 15;          // reduced frame rate while asleep
constexpr uint32_t kTouchPollIntervalMs = 8;
constexpr uint32_t kMaxUpdateStepMs = 100;  // clamp for long stalls

constexpr bool kShowFpsDefault = false;
constexpr bool kShowDebugDefault = false;

constexpr int kConsoleLineMax = 320;  // "wifi addhex" and "spotify set" lines from the setup page

}  // namespace cfg
