// Parameter sets describing the look of the eyes.
//
// EyeParams / FaceParams are the morphable "expression" parameters. Emotion
// presets are FaceParams, and transitions interpolate between them.
//
// EyeFrame / FrameState are the fully resolved, screen-space values for one
// rendered frame (after gaze, blink, breathing and safe-area clamping).
#pragma once

#include <cstdint>

#include "../common/Types.h"

namespace re {

// Conventions:
//  * "inner" means the side facing the other eye. Positive lid angles lower the
//    lid on the inner side (angry); negative angles lower the outer side (sad).
//  * Lid values are fractions of the eye height covered (0 = open, 1 = closed).
struct EyeParams {
  float offsetX = 0.0f;  // px, positive = towards the inner side
  float offsetY = 0.0f;  // px, positive = down
  float width = 0.0f;
  float height = 0.0f;
  float radius = 0.0f;
  float upperLid = 0.0f;
  float upperLidAngle = 0.0f;  // radians
  float lowerLid = 0.0f;
  float lowerLidAngle = 0.0f;  // radians, positive = inner side higher
  float happy = 0.0f;          // 0..1, ^ shaped cut from below
  float heart = 0.0f;          // 0..1, morph into a heart
  float rotation = 0.0f;       // radians, positive = inner side down
  float closed = 0.0f;         // 0..1, vertical squash into a line
  float scale = 1.0f;
  Color color;
  float glow = 1.0f;           // multiplier of cfg::kGlowIntensity
  float brightness = 1.0f;
};

struct FaceParams {
  EyeParams left;   // eye on the left side of the screen
  EyeParams right;  // eye on the right side of the screen
  float gazeBiasX = 0.0f;  // added to the gaze (gaze units)
  float gazeBiasY = 0.0f;
  float gazeSpeed = 1.0f;  // multiplier for gaze movement speed
  float blinkRate = 1.0f;  // multiplier for blink frequency (0 = no blinks)
};

EyeParams lerpEye(const EyeParams& a, const EyeParams& b, float t);
FaceParams lerpFace(const FaceParams& a, const FaceParams& b, float t);

// Fully resolved eye for rendering, in screen coordinates.
struct EyeFrame {
  float cx = 0.0f;
  float cy = 0.0f;
  float halfW = 0.0f;
  float halfH = 0.0f;       // after closing / blinking
  float fullHeight = 0.0f;  // height before closing (lid reference)
  float radius = 0.0f;
  float upperLid = 0.0f;
  float upperLidAngle = 0.0f;
  float lowerLid = 0.0f;
  float lowerLidAngle = 0.0f;
  float happy = 0.0f;
  float heart = 0.0f;
  float rotation = 0.0f;    // screen space
  bool mirror = false;      // true for the right eye (inner side = -x)
  Color color;              // final color incl. brightness
  float glow = 0.0f;        // final glow intensity 0..1
  Rect bounds;              // conservative pixel bounds incl. glow
};

struct FrameState {
  EyeFrame eyes[2];
  float zzz = 0.0f;         // visibility of the sleeping Z characters
  float zzzPhase = 0.0f;    // 0..1 animation phase
  Rect zzzBounds;
};

// Bounding box of an eye (including glow), conservative.
Rect computeEyeBounds(const EyeFrame& e);

// Largest distance from the display center of any lit pixel of the eye
// (including glow). Used to keep eyes inside the round screen.
float eyeMaxRadius(const EyeFrame& e, float centerX, float centerY);

}  // namespace re
