#include <cmath>

#include "common/Random.h"
#include "config.h"
#include "eyes/EyeRenderer.h"
#include "eyes/EyesEngine.h"
#include "input/TouchTransform.h"
#include "test_framework.h"

using namespace re;

namespace {

void settle(EyesEngine& e, int ms = 1500) {
  for (int t = 0; t < ms; t += 16) e.update(16);
}

}  // namespace

TEST_CASE("unit", gaze_target_is_clamped) {
  Random rng(1);
  EyesEngine e(rng);
  e.setGazeTarget(5.0f, -9.0f);
  CHECK_NEAR(e.gazeTarget().x, 1.0f, 1e-6);
  CHECK_NEAR(e.gazeTarget().y, -1.0f, 1e-6);
}

TEST_CASE("unit", gaze_moves_eyes_in_the_right_direction) {
  Random rng(1);
  EyesEngine e(rng);
  e.setAutoBlink(false);
  e.setMicroMovements(false);
  settle(e);
  FrameState c = e.computeFrame();
  e.setGazeTarget(-1.0f, 0.0f);
  settle(e);
  FrameState l = e.computeFrame();
  CHECK(l.eyes[0].cx < c.eyes[0].cx - 10.0f);
  CHECK(l.eyes[1].cx < c.eyes[1].cx - 10.0f);
  e.setGazeTarget(0.0f, 1.0f);
  settle(e);
  FrameState d = e.computeFrame();
  CHECK(d.eyes[0].cy > c.eyes[0].cy + 10.0f);
  e.setGazeTarget(0.0f, -1.0f);
  settle(e);
  FrameState u = e.computeFrame();
  CHECK(u.eyes[0].cy < c.eyes[0].cy - 10.0f);
}

TEST_CASE("unit", gaze_never_leaves_safe_area) {
  // Every emotion x every direction x blink states must stay inside the circle.
  const float dirs[9][2] = {{0, 0}, {-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
  int checked = 0;
  for (int em = 0; em < kEmotionCount; ++em) {
    for (const auto& d : dirs) {
      Random rng(3);
      EyesEngine e(rng);
      e.setAutoBlink(false);
      e.setEmotion(static_cast<Emotion>(em));
      e.setGazeTarget(d[0], d[1]);
      // Check every frame of the transition, not only the end state.
      for (int t = 0; t < 1500; t += 16) {
        e.update(16);
        FrameState fs = e.computeFrame();
        for (int i = 0; i < 2; ++i) {
          float r = eyeMaxRadius(fs.eyes[i], cfg::kDisplayCenterX, cfg::kDisplayCenterY);
          CHECK_MSG(r <= cfg::kSafeRadius + 0.01f, "emotion %s dir %g,%g r=%.2f",
                    emotionName(static_cast<Emotion>(em)), d[0], d[1], r);
          CHECK(fs.eyes[i].bounds.x0 >= 0 && fs.eyes[i].bounds.x1 <= cfg::kDisplayWidth);
          CHECK(fs.eyes[i].bounds.y0 >= 0 && fs.eyes[i].bounds.y1 <= cfg::kDisplayHeight);
          ++checked;
        }
      }
    }
  }
  CHECK(checked > 1000);
}

TEST_CASE("unit", gaze_range_is_not_over_clamped) {
  // The safe-area clamp must not eat the gaze range of the neutral face.
  const float dirs[8][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
  for (int i = 0; i < 8; ++i) {
    Random rng(1);
    EyesEngine e(rng);
    e.setAutoBlink(false);
    e.setMicroMovements(false);
    e.setGazeTarget(dirs[i][0], dirs[i][1]);
    settle(e);
    e.computeFrame();
    const bool diagonal = dirs[i][0] != 0 && dirs[i][1] != 0;
    CHECK_MSG(e.lastClampFactor() >= (diagonal ? 0.7f : 0.95f), "dir %g,%g clamp %.2f", dirs[i][0], dirs[i][1],
              e.lastClampFactor());
  }
}

TEST_CASE("unit", neutral_face_is_symmetric) {
  Random rng(1);
  EyesEngine e(rng);
  e.setAutoBlink(false);
  e.setMicroMovements(false);
  settle(e);
  FrameState fs = e.computeFrame();
  CHECK_NEAR(fs.eyes[0].cx + fs.eyes[1].cx, 2.0f * cfg::kDisplayCenterX, 0.01);
  CHECK_NEAR(fs.eyes[0].cy, fs.eyes[1].cy, 0.01);
  CHECK_NEAR(fs.eyes[0].halfW, fs.eyes[1].halfW, 0.01);
  CHECK_NEAR(fs.eyes[0].halfH, fs.eyes[1].halfH, 0.01);
  CHECK_NEAR(fs.eyes[1].cx - fs.eyes[0].cx, cfg::kEyeSpacing, 0.5);
  CHECK_NEAR(fs.eyes[0].halfW * 2.0f, cfg::kEyeWidth, cfg::kEyeWidth * 0.02f);
  CHECK_NEAR(fs.eyes[0].halfH * 2.0f, cfg::kEyeHeight, cfg::kEyeHeight * 0.02f);
  CHECK(!fs.eyes[0].mirror && fs.eyes[1].mirror);
}

TEST_CASE("unit", blink_closes_and_reopens_without_changing_emotion) {
  Random rng(1);
  EyesEngine e(rng);
  e.setAutoBlink(false);
  e.setEmotion(Emotion::Angry);
  settle(e, 600);
  const float openH = e.computeFrame().eyes[0].halfH;
  e.blink();
  float minH = openH;
  for (int t = 0; t < 400; t += 8) {
    e.update(8);
    float h = e.computeFrame().eyes[0].halfH;
    if (h < minH) minH = h;
    CHECK(e.emotion() == Emotion::Angry);
  }
  CHECK(minH <= cfg::kClosedEyeThickness * 0.5f + 0.01f);
  CHECK(!e.isBlinking());
  CHECK_NEAR(e.computeFrame().eyes[0].halfH, openH, 1.5);
  CHECK(e.emotions().current().left.upperLid > 0.3f);  // still angry after reopening
}

TEST_CASE("unit", emotion_change_does_not_interrupt_blink_or_gaze) {
  Random rng(1);
  EyesEngine e(rng);
  e.setAutoBlink(false);
  e.setMicroMovements(false);
  e.setGazeTarget(1.0f, 0.0f);
  settle(e);
  const float gx = e.gaze().x;
  e.blink();
  e.update(40);
  CHECK(e.isBlinking());
  const float amount = e.blinkAmount();
  e.setEmotion(Emotion::Happy);
  e.update(8);
  CHECK(e.isBlinking());
  CHECK(e.blinkAmount() >= amount);  // blink continues closing
  CHECK_NEAR(e.gaze().x, gx, 0.02);  // gaze not reset
}

TEST_CASE("unit", auto_blink_interval_is_randomized_2_to_6_s) {
  Random rng(9);
  EyesEngine e(rng);
  e.setMicroMovements(false);
  uint32_t last = e.blinkCount();
  int lastT = 0, minGap = 1 << 30, maxGap = 0, blinks = 0;
  for (int t = 0; t < 120000; t += 10) {
    e.update(10);
    if (e.blinkCount() != last) {
      int gap = t - lastT;
      bool isDoubleSecond = gap < 1000;  // second blink of a double blink
      if (!isDoubleSecond && blinks > 0) {
        if (gap < minGap) minGap = gap;
        if (gap > maxGap) maxGap = gap;
      }
      lastT = t;
      last = e.blinkCount();
      ++blinks;
    }
  }
  CHECK(blinks > 20);
  CHECK_MSG(minGap >= 1900, "min gap %d", minGap);
  CHECK_MSG(maxGap <= 6600, "max gap %d", maxGap);
  CHECK(maxGap - minGap > 1500);  // actually random
}

TEST_CASE("unit", touch_transform_rotation_and_mirror) {
  TouchTransform t;
  TouchSample s;
  s.pressed = true;
  s.x = 10;
  s.y = 20;
  t.rotation = 0;
  TouchSample o = t.apply(s);
  CHECK(o.x == 10 && o.y == 20);
  t.rotation = 180;
  o = t.apply(s);
  CHECK(o.x == 349 && o.y == 339);
  t.rotation = 90;
  o = t.apply(s);
  CHECK(o.x == 339 && o.y == 10);
  t.rotation = 270;
  o = t.apply(s);
  CHECK(o.x == 20 && o.y == 349);
  t.rotation = 0;
  t.mirrorX = true;
  o = t.apply(s);
  CHECK(o.x == 349 && o.y == 20);
  t.mirrorX = false;
  t.mirrorY = true;
  o = t.apply(s);
  CHECK(o.x == 10 && o.y == 339);
  // Out-of-range raw values are clamped.
  t.mirrorY = false;
  s.x = 500;
  s.y = -4;
  o = t.apply(s);
  CHECK(o.x == 359 && o.y == 0);
}

TEST_CASE("unit", sdf_inside_outside) {
  Random rng(1);
  EyesEngine e(rng);
  e.setAutoBlink(false);
  e.setMicroMovements(false);
  settle(e);
  FrameState fs = e.computeFrame();
  const EyeFrame& l = fs.eyes[0];
  CHECK(eyeDistance(l, l.cx, l.cy) < -20.0f);
  CHECK(eyeDistance(l, l.cx + l.halfW + 5.0f, l.cy) > 4.0f);
  CHECK_NEAR(eyeDistance(l, l.cx + l.halfW, l.cy), 0.0f, 0.6);
  CHECK(eyeDistance(l, cfg::kDisplayCenterX, cfg::kDisplayCenterY) > 5.0f);  // gap between eyes
}
