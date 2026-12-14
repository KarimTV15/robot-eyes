#include "common/Easing.h"
#include "common/Random.h"
#include "test_framework.h"

using namespace re;

TEST_CASE("unit", easing_endpoints) {
  const ease::Curve curves[] = {ease::Curve::Linear, ease::Curve::Smoothstep, ease::Curve::InCubic,
                                ease::Curve::OutCubic, ease::Curve::InOutCubic, ease::Curve::Spring};
  for (ease::Curve c : curves) {
    CHECK_NEAR(ease::apply(c, 0.0f), 0.0f, 1e-5);
    CHECK_NEAR(ease::apply(c, 1.0f), 1.0f, 1e-5);
    // Inputs outside [0,1] are clamped.
    CHECK_NEAR(ease::apply(c, -3.0f), 0.0f, 1e-5);
    CHECK_NEAR(ease::apply(c, 7.0f), 1.0f, 1e-5);
  }
}

TEST_CASE("unit", easing_monotonic_and_shape) {
  float prev[5] = {0, 0, 0, 0, 0};
  for (int i = 1; i <= 100; ++i) {
    float t = i / 100.0f;
    float v[5] = {ease::smoothstep01(t), ease::easeInCubic(t), ease::easeOutCubic(t),
                  ease::easeInOutCubic(t), t};
    for (int k = 0; k < 5; ++k) {
      CHECK(v[k] >= prev[k] - 1e-6f);
      prev[k] = v[k];
    }
  }
  CHECK_NEAR(ease::easeInOutCubic(0.5f), 0.5f, 1e-5);
  CHECK_NEAR(ease::smoothstep01(0.5f), 0.5f, 1e-5);
  CHECK(ease::easeInCubic(0.3f) < 0.3f);   // slow start
  CHECK(ease::easeOutCubic(0.3f) > 0.3f);  // fast start
  CHECK_NEAR(ease::smoothstep(10.0f, 20.0f, 15.0f), 0.5f, 1e-5);
}

TEST_CASE("unit", easing_spring_overshoots_and_settles) {
  float maxV = 0.0f;
  for (int i = 0; i <= 200; ++i) {
    float v = ease::springOut(i / 200.0f);
    if (v > maxV) maxV = v;
  }
  CHECK(maxV > 1.0f);   // spring-like overshoot
  CHECK(maxV < 1.25f);  // but subtle
  CHECK_NEAR(ease::springOut(0.98f), 1.0f, 0.05);
}

TEST_CASE("unit", smoothdamp_converges_without_jumps) {
  ease::SmoothDamp s;
  s.reset(0.0f);
  float prev = 0.0f;
  float maxStep = 0.0f;
  for (int i = 0; i < 120; ++i) {  // 2 s at 60 Hz
    s.update(1.0f, 0.12f, 1.0f / 60.0f);
    float step = s.value - prev;
    if (step > maxStep) maxStep = step;
    prev = s.value;
  }
  CHECK_NEAR(s.value, 1.0f, 0.01);
  CHECK(maxStep < 0.2f);  // no single-frame jump
  // Stable with a huge time step.
  s.reset(0.0f);
  s.update(1.0f, 0.12f, 5.0f);
  CHECK(s.value <= 1.05f && s.value >= 0.0f);
  // Retargeting keeps the value continuous.
  s.reset(0.0f);
  for (int i = 0; i < 6; ++i) s.update(1.0f, 0.12f, 1.0f / 60.0f);
  float before = s.value;
  s.update(-1.0f, 0.12f, 0.0f);  // zero dt: value unchanged
  CHECK_NEAR(s.value, before, 1e-6);
}

TEST_CASE("unit", random_is_deterministic_and_in_range) {
  Random a(7), b(7);
  for (int i = 0; i < 1000; ++i) {
    CHECK(a.nextU32() == b.nextU32());
    float f = a.next01();
    b.next01();
    CHECK(f >= 0.0f && f < 1.0f);
    int r = a.rangeInt(-3, 4);
    b.rangeInt(-3, 4);
    CHECK(r >= -3 && r <= 4);
    uint32_t u = a.rangeU32(2000, 6000);
    b.rangeU32(2000, 6000);
    CHECK(u >= 2000 && u <= 6000);
  }
}
