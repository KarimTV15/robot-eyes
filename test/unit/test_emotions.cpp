#include <cstring>

#include "config.h"
#include "eyes/EmotionSystem.h"
#include "test_framework.h"

using namespace re;

namespace {

bool eyeValid(const EyeParams& e) {
  return e.width > 10.0f && e.height > 10.0f && e.radius >= 0.0f && e.upperLid >= 0.0f &&
         e.upperLid < 1.0f && e.lowerLid >= 0.0f && e.lowerLid < 1.0f && e.happy >= 0.0f &&
         e.happy <= 1.0f && e.heart >= 0.0f && e.heart <= 1.0f && e.closed >= 0.0f &&
         e.closed <= 1.0f && e.scale > 0.5f && e.brightness > 0.2f && e.color.b > 0.5f;
}

// Blue identity: blue is the dominant channel for every preset.
bool isBlue(const EyeParams& e) { return e.color.b >= e.color.r && e.color.b >= e.color.g; }

}  // namespace

TEST_CASE("unit", emotion_names_roundtrip) {
  for (int i = 0; i < kPublicEmotionCount; ++i) {
    Emotion e = static_cast<Emotion>(i), back;
    CHECK(emotionFromName(emotionName(e), back));
    CHECK(back == e);
  }
  Emotion e;
  CHECK(emotionFromName("HaPpY", e) && e == Emotion::Happy);
  CHECK(emotionFromName("LOVE", e) && e == Emotion::Love);
  CHECK(!emotionFromName("asleep", e));  // internal, not selectable
  CHECK(!emotionFromName("grumpy", e));
  CHECK(!emotionFromName("", e));
  CHECK(!emotionFromName(nullptr, e));
}

TEST_CASE("unit", emotion_presets_valid) {
  for (int i = 0; i < kEmotionCount; ++i) {
    const EmotionPreset& p = emotionPreset(static_cast<Emotion>(i));
    CHECK_MSG(eyeValid(p.face.left) && eyeValid(p.face.right), "preset %s", emotionName(static_cast<Emotion>(i)));
    CHECK_MSG(isBlue(p.face.left) && isBlue(p.face.right), "preset %s not blue", emotionName(static_cast<Emotion>(i)));
    CHECK(p.transitionMs > 0);
    CHECK(p.face.gazeSpeed > 0.1f);
  }
  // Characteristic features of each expression.
  const FaceParams& n = emotionPreset(Emotion::Neutral).face;
  CHECK(n.left.upperLid == 0.0f && n.left.happy == 0.0f && n.left.heart == 0.0f);
  CHECK(emotionPreset(Emotion::Happy).face.left.happy > 0.9f);
  CHECK(emotionPreset(Emotion::Sad).face.left.upperLidAngle < 0.0f);    // outer side droops
  CHECK(emotionPreset(Emotion::Sad).face.gazeBiasY > 0.0f);             // looks down
  CHECK(emotionPreset(Emotion::Angry).face.left.upperLidAngle > 0.0f);  // inner side down
  CHECK(emotionPreset(Emotion::Angry).face.left.height < n.left.height);
  CHECK(emotionPreset(Emotion::Tired).face.left.upperLid > 0.4f);
  CHECK(emotionPreset(Emotion::Tired).face.gazeSpeed < 1.0f);
  CHECK(emotionPreset(Emotion::Surprised).face.left.width > n.left.width);
  CHECK(emotionPreset(Emotion::Surprised).face.left.height > n.left.height);
  CHECK(emotionPreset(Emotion::Love).face.left.heart > 0.9f);
  const FaceParams& s = emotionPreset(Emotion::Suspicious).face;
  CHECK(s.left.upperLid != s.right.upperLid);  // asymmetric
  CHECK(s.gazeBiasX != 0.0f);                  // sideways
  const FaceParams& w = emotionPreset(Emotion::Wink).face;
  CHECK(w.right.closed > 0.9f && w.left.closed < 0.1f);
  CHECK(emotionPreset(Emotion::Asleep).face.left.closed > 0.9f);
}

TEST_CASE("unit", emotion_intensity_blends_with_neutral) {
  FaceParams zero = emotionFace(Emotion::Angry, 0.0f);
  FaceParams full = emotionFace(Emotion::Angry, 1.0f);
  FaceParams half = emotionFace(Emotion::Angry, 0.5f);
  const FaceParams& n = emotionPreset(Emotion::Neutral).face;
  CHECK_NEAR(zero.left.upperLid, n.left.upperLid, 1e-6);
  CHECK_NEAR(full.left.upperLid, emotionPreset(Emotion::Angry).face.left.upperLid, 1e-6);
  CHECK_NEAR(half.left.upperLid, 0.5f * full.left.upperLid, 1e-5);
}

TEST_CASE("unit", emotion_transition_reaches_target) {
  EmotionSystem es;
  es.setTarget(Emotion::Surprised);
  CHECK(es.isTransitioning());
  const uint32_t d = emotionPreset(Emotion::Surprised).transitionMs;
  for (uint32_t t = 0; t < d + 50; t += 16) es.update(16);
  CHECK(!es.isTransitioning());
  CHECK_NEAR(es.current().left.width, emotionPreset(Emotion::Surprised).face.left.width, 1e-4);
  CHECK(es.target() == Emotion::Surprised);
  // Setting the same target again does not restart the transition.
  es.setTarget(Emotion::Surprised);
  CHECK(!es.isTransitioning());
}

TEST_CASE("unit", emotion_transition_interruption_is_continuous) {
  EmotionSystem es;
  es.setTarget(Emotion::Angry);
  for (int i = 0; i < 6; ++i) es.update(16);  // mid-transition
  CHECK(es.isTransitioning());
  const FaceParams before = es.current();
  es.setTarget(Emotion::Love);  // interrupt
  const FaceParams after = es.current();
  // No jump at the moment of retargeting.
  CHECK_NEAR(after.left.upperLid, before.left.upperLid, 1e-6);
  CHECK_NEAR(after.left.height, before.left.height, 1e-6);
  CHECK_NEAR(after.left.heart, before.left.heart, 1e-6);
  // The next frame moves only a small step.
  es.update(16);
  CHECK(std::fabs(es.current().left.height - before.left.height) < 12.0f);
  CHECK(std::fabs(es.current().left.heart - before.left.heart) < 0.2f);
  for (int i = 0; i < 60; ++i) es.update(16);
  CHECK_NEAR(es.current().left.heart, 1.0f, 1e-4);
}

TEST_CASE("unit", emotion_snap) {
  EmotionSystem es;
  es.snapTo(Emotion::Asleep);
  CHECK(!es.isTransitioning());
  CHECK_NEAR(es.current().left.closed, 1.0f, 1e-6);
}
