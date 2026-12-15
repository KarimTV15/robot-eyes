// Central configuration for the Robot Eyes application.
//
// Every tunable value of the eyes, animations, behaviour and gestures lives
// here so that no magic numbers are scattered through the code. The same
// values are used by the desktop emulator and by the ESP32-S3 firmware.
//
// Pin assignments live in hardware_config.h, application/runtime settings in
// app_config.h.
#pragma once

#include <cstdint>

#include "app_config.h"

namespace cfg {

// ---------------------------------------------------------------- display --
constexpr int kDisplayWidth = 360;
constexpr int kDisplayHeight = 360;
constexpr float kDisplayCenterX = 180.0f;
constexpr float kDisplayCenterY = 180.0f;
// Radius of the physically visible round area.
constexpr float kClipRadius = 180.0f;
// Every lit pixel of the eyes (including the faint glow) must stay inside
// this radius. Gaze is reduced automatically where it would cross it.
constexpr float kSafeRadius = 172.0f;

// ----------------------------------------------------------------- colors --
// Colors are 0..255 RGB. They are converted to RGB565 when rendering.
constexpr uint8_t kBackgroundR = 0;
constexpr uint8_t kBackgroundG = 0;
constexpr uint8_t kBackgroundB = 0;

constexpr uint8_t kEyeColorR = 30;
constexpr uint8_t kEyeColorG = 150;
constexpr uint8_t kEyeColorB = 255;

// Subtle vertical shading inside the eye (top slightly brighter). 0 = flat.
constexpr float kEyeShade = 0.10f;

// Glow around the eye edge.
constexpr float kGlowRadius = 9.0f;       // px
constexpr float kGlowIntensity = 0.38f;   // 0..1 at the edge

// ------------------------------------------------------------ eye geometry --
// Overall eye size: one factor scales width, height and corner radius
// together, so the shape stays identical (1.0 = original 104 x 140 px eyes).
constexpr float kEyeScale = 0.80f;
constexpr float kEyeBaseWidth = 104.0f;
constexpr float kEyeBaseHeight = 140.0f;
constexpr float kEyeBaseCornerRadius = 30.0f;
constexpr float kEyeWidth = kEyeBaseWidth * kEyeScale;
constexpr float kEyeHeight = kEyeBaseHeight * kEyeScale;
constexpr float kEyeCornerRadius = kEyeBaseCornerRadius * kEyeScale;
// Free gap between the two eyes (edge to edge); kept constant when the eye
// size changes. The pair is always centered horizontally on the display.
constexpr float kEyeGap = 36.0f;
// Distance between the two eye centers (derived).
constexpr float kEyeSpacing = kEyeWidth + kEyeGap;
// Vertical position of the eye centers relative to the display center.
constexpr float kEyeOffsetY = 0.0f;
// Thickness of a fully closed eye (blink / sleep), drawn as a thin line.
constexpr float kClosedEyeThickness = 5.0f;

// Maximum eye displacement (px) for gaze = +-1.
constexpr float kGazeRangeX = 26.0f;
constexpr float kGazeRangeY = 20.0f;
// Happy ^ shape: a circle (radius = factor x half eye width) cuts the eye
// from below; depth is the fraction of the eye height removed at the center.
constexpr float kHappyCutDepth = 0.78f;
constexpr float kHappyCutRadius = 1.45f;
// Eye on the side the robot looks towards grows by this fraction (perspective).
constexpr float kGazePerspective = 0.03f;

// Subtle breathing scale and its period.
constexpr float kBreathingAmplitude = 0.008f;
constexpr uint32_t kBreathingPeriodMs = 4200;

// Happy expression bounce.
constexpr float kHappyBouncePx = 1.6f;
constexpr float kHappyBounceHz = 1.3f;

// Love expression heartbeat pulse.
constexpr float kHeartPulseAmount = 0.05f;
constexpr float kHeartPulseHz = 1.1f;

// ------------------------------------------------------------- animation --
// Gaze follows its target with a critically damped spring (smooth time, s).
constexpr float kGazeSmoothTime = 0.11f;
constexpr float kTouchFollowSmoothTime = 0.07f;
// Default emotion morph duration.
constexpr uint32_t kEmotionTransitionMs = 320;

// Blinking.
constexpr uint32_t kBlinkIntervalMinMs = 2000;
constexpr uint32_t kBlinkIntervalMaxMs = 6000;
constexpr uint32_t kBlinkCloseMs = 70;
constexpr uint32_t kBlinkClosedHoldMs = 45;
constexpr uint32_t kBlinkOpenMs = 120;
constexpr uint32_t kDoubleBlinkGapMs = 90;
constexpr float kDoubleBlinkChance = 0.18f;

// Micro-movements (tiny saccades) while awake.
constexpr uint32_t kMicroMoveIntervalMinMs = 700;
constexpr uint32_t kMicroMoveIntervalMaxMs = 2600;
constexpr float kMicroMoveAmount = 0.035f;  // in gaze units
constexpr float kMicroMoveSmoothTime = 0.05f;

// Zzz while sleeping.
constexpr float kZzzSize = 13.0f;
constexpr uint32_t kZzzCycleMs = 2400;

// -------------------------------------------------------------- behavior --
constexpr uint32_t kBootClosedMs = 350;       // eyes stay closed after boot
constexpr uint32_t kBootOpenMs = 900;         // eyes open slowly
// Without interaction the robot goes AWAKE -> IDLE after this time.
constexpr uint32_t kIdleDelayMs = 4000;
// Sleep is MANUAL ONLY (SLEEP_MODE.md): a deliberate double tap on the eyes
// puts the robot to sleep, a second double tap wakes it. There is no
// inactivity timeout, no automatic dimming and no display shutdown.
// Eyes close slowly when falling asleep (ENTERING_SLEEP).
constexpr uint32_t kFallAsleepCloseMs = 2200;
// While asleep the closed eyes "breathe": slow bob, lid swell and glow.
constexpr uint32_t kSleepBreathPeriodMs = 5200;
constexpr float kSleepBreathBobPx = 3.0f;
constexpr float kSleepBreathSwellPx = 3.0f;    // extra closed-lid thickness at the peak
constexpr float kSleepBreathGlow = 0.18f;      // +-18 % brightness
// Wake-up sequence timings.
constexpr uint32_t kWakeOpenMs = 900;
constexpr uint32_t kWakeBlinkAtMs = 1250;
constexpr uint32_t kWakeReactionAtMs = 1600;
constexpr uint32_t kWakeReactionMs = 1300;

// Idle actions.
constexpr uint32_t kIdleActionGapMinMs = 1400;
constexpr uint32_t kIdleActionGapMaxMs = 4200;
constexpr uint32_t kIdleLookHoldMinMs = 700;
constexpr uint32_t kIdleLookHoldMaxMs = 2200;
constexpr uint32_t kIdleExpressionMs = 1400;

// Reactions.
constexpr uint32_t kTapReactionMs = 1500;
// After a tap the eyes glance toward the touched spot for this long, scaled
// by kTapLookStrength (0 = no glance).
constexpr uint32_t kTapLookMs = 650;
constexpr float kTapLookStrength = 0.55f;
constexpr uint32_t kDoubleTapReactionMs = 1900;
constexpr uint32_t kWinkReactionMs = 900;
constexpr uint32_t kSwipeLookMs = 900;
constexpr uint32_t kAnnoyedMs = 550;
constexpr uint32_t kAngryMs = 1900;
// Debug commands: 0 = hold until reset / another command.
constexpr uint32_t kDebugEmotionHoldMs = 0;
constexpr uint32_t kDebugLookHoldMs = 4000;
constexpr uint32_t kDemoStepMs = 1900;

// Backlight levels (0..1). Sleep keeps the display visibly on: by default
// the same level as awake (the sleeping eyes themselves are dimmer).
constexpr float kBacklightAwake = 0.85f;
constexpr float kBacklightSleep = kBacklightAwake;
constexpr float kBacklightSleepMin = 0.30f;    // never lower than this while asleep
static_assert(kBacklightSleep >= kBacklightSleepMin, "sleep must not switch the display off");
constexpr uint32_t kBacklightDimMs = 1800;
constexpr uint32_t kBacklightRestoreMs = 300;

// ---------------------------------------------------------------- touch --
// Touch coordinate transform applied before gesture recognition.
// Rotation in degrees (0, 90, 180, 270), then optional mirroring.
constexpr int kTouchRotation = 0;
constexpr bool kTouchMirrorX = false;
constexpr bool kTouchMirrorY = false;

constexpr uint32_t kTouchPressDebounceMs = 10;
constexpr uint32_t kTouchReleaseDebounceMs = 35;
constexpr float kTouchSmoothingMs = 25.0f;     // position low-pass time constant

// Gesture thresholds.
constexpr float kTapMoveTolerancePx = 14.0f;   // movement allowed for tap/long press
constexpr uint32_t kTapMaxMs = 320;            // longer = not a tap
constexpr uint32_t kMultiTapGapMs = 350;       // max gap between taps of a sequence (sleep double tap)
constexpr uint32_t kMultiTapMinGapMs = 35;     // faster = touch bounce, ignored
constexpr float kMultiTapMaxDistPx = 60.0f;
constexpr uint32_t kLongPressMs = 650;
constexpr float kSwipeMinDistPx = 60.0f;
constexpr uint32_t kSwipeMaxMs = 550;
constexpr float kSwipeAxisRatio = 1.5f;        // dominant axis must be this much larger
constexpr int kRapidTapCount = 4;
constexpr uint32_t kRapidTapWindowMs = 1700;
// Touch follow: finger offset (px from center) that maps to gaze = 1.
constexpr float kFollowRangePx = 120.0f;

// ------------------------------------------------------ drink reminder --
// Every kDrinkDefaultIntervalMin minutes a glass of water appears under the
// eyes and fills up ("Trinkpause!"). A tap means "drunk": the robot sips the
// glass empty and smiles. Never shown while asleep or on another screen; a
// due reminder waits for the eyes (DRINK_REMINDER.md).
constexpr uint32_t kDrinkDefaultIntervalMin = 60;  // 0 = off
constexpr uint32_t kDrinkMaxIntervalMin = 240;     // console 'drink <minutes>'
constexpr uint32_t kDrinkQuietMs = 1500;     // no touch for this long before it appears
constexpr uint32_t kDrinkAppearMs = 700;     // glass pops in, eyes "oh!"
constexpr uint32_t kDrinkFillMs = 2400;      // water pours in
constexpr uint32_t kDrinkHoldMs = 120000;    // waits this long for the tap
constexpr uint32_t kDrinkSipMs = 2200;       // drinking after the tap
constexpr uint32_t kDrinkVanishMs = 650;     // glass fades away
constexpr float kDrinkFullLevel = 0.82f;     // water level when full (0..1)
// Glass geometry (below the eyes, inside the round display).
constexpr float kDrinkGlassCx = 180.0f;
constexpr float kDrinkGlassTop = 258.0f;
constexpr float kDrinkGlassHeight = 62.0f;
constexpr float kDrinkGlassTopWidth = 54.0f;
constexpr float kDrinkGlassBottomWidth = 42.0f;
constexpr int kDrinkTextBaseline = 86;       // "Trinkpause!" above the eyes
constexpr uint32_t kDrinkWaveMs = 1400;      // one wave period on the water

// ------------------------------------------------------ screens & to-do --
// A swipe left or right on the eyes opens the dashboard; on the dashboard
// and its sections a horizontal swipe goes one level back.
constexpr uint32_t kScreenSlideOutMs = 110;  // old screen slides out and fades
constexpr uint32_t kScreenSlideInMs = 150;   // new screen slides in
constexpr int kScreenSlideDistPx = 60;
constexpr uint32_t kTodoIdleReturnMs = 60000;  // back to the eyes without touch
constexpr uint32_t kMenuIdleReturnMs = 60000;  // dashboard screens: back to the eyes
constexpr uint32_t kMenuTapMaxMs = 700;        // menu buttons: longer press is no tap
constexpr uint32_t kMenuPressFeedbackMs = 40;  // pressed look after this long

// To-do layout (circular 360x360 display).
// The header (back pill, "Aufgaben", count) is ui::drawSectionHeader.
constexpr int kTodoListTop = 112;      // top of the scrolling list
constexpr int kTodoListBottom = 296;   // bottom of the scrolling list
constexpr int kTodoFadePx = 22;        // soft fade at list edges with more content beyond
constexpr int kTodoListPadding = 4;    // space above the first / below the last card
constexpr int kTodoRowHeight = 58;
constexpr int kTodoCardHeight = 50;
constexpr int kTodoCardLeft = 44;
constexpr int kTodoCardRight = 316;
constexpr int kTodoSectionHeight = 36;  // "ERLEDIGT" divider
constexpr int kTodoStatusBaseline = 326;

// To-do scrolling and touch.
constexpr float kTodoFlingFriction = 5.0f;      // velocity decay per second
constexpr float kTodoMaxFlingPxPerS = 2600.0f;
constexpr float kTodoOverscrollFactor = 0.35f;  // rubber band strength
constexpr float kTodoSpringPerS = 14.0f;        // spring back / keyboard scroll speed
constexpr uint32_t kTodoPressHighlightMs = 70;  // press feedback delay (avoids flashing while scrolling)
constexpr uint32_t kTodoResortDelayMs = 900;    // a toggled task moves to its section after this
constexpr uint32_t kTodoCheckAnimMs = 220;

// To-do colors (0..255 RGB).
constexpr uint8_t kTodoTextR = 232, kTodoTextG = 240, kTodoTextB = 255;
constexpr uint8_t kTodoDimR = 104, kTodoDimG = 122, kTodoDimB = 150;
constexpr uint8_t kTodoCardR = 9, kTodoCardG = 20, kTodoCardB = 38;
constexpr uint8_t kTodoCardPressedR = 18, kTodoCardPressedG = 40, kTodoCardPressedB = 72;
constexpr uint8_t kPrioHighR = 255, kPrioHighG = 112, kPrioHighB = 92;
constexpr uint8_t kPrioLowR = 96, kPrioLowG = 110, kPrioLowB = 132;
constexpr uint8_t kSyncOkR = 70, kSyncOkG = 215, kSyncOkB = 160;

}  // namespace cfg
