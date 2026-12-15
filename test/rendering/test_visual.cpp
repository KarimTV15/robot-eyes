// Visual regression: renders every expression deterministically, checks
// geometric properties of the actual pixels and compares against reviewed
// golden images in test/rendering/golden (update with --update-golden).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "config.h"
#include "support/SimHarness.h"
#include "test_framework.h"

#ifdef _WIN32
#include <direct.h>
#define RE_MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define RE_MKDIR(p) mkdir(p, 0755)
#endif

using namespace re;

namespace {

constexpr int W = cfg::kDisplayWidth;
constexpr int H = cfg::kDisplayHeight;

struct Image {
  std::vector<uint8_t> rgb;  // W*H*3
  uint8_t r(int x, int y) const { return rgb[(static_cast<size_t>(y) * W + x) * 3]; }
  uint8_t g(int x, int y) const { return rgb[(static_cast<size_t>(y) * W + x) * 3 + 1]; }
  uint8_t b(int x, int y) const { return rgb[(static_cast<size_t>(y) * W + x) * 3 + 2]; }
  int maxc(int x, int y) const {
    int m = r(x, y);
    if (g(x, y) > m) m = g(x, y);
    if (b(x, y) > m) m = b(x, y);
    return m;
  }
};

Image fromFramebuffer(const std::vector<uint16_t>& fb) {
  Image img;
  img.rgb.resize(static_cast<size_t>(W) * H * 3);
  for (int i = 0; i < W * H; ++i) {
    uint8_t r, g, b;
    unpackRGB565(fb[static_cast<size_t>(i)], r, g, b);
    img.rgb[static_cast<size_t>(i) * 3] = r;
    img.rgb[static_cast<size_t>(i) * 3 + 1] = g;
    img.rgb[static_cast<size_t>(i) * 3 + 2] = b;
  }
  return img;
}

// Deterministic render of a state given by console commands.
Image renderState(const char* cmd1, const char* cmd2 = nullptr, uint32_t settleMs = 1500,
                  std::vector<uint16_t>* fbOut = nullptr) {
  test::SimHarness h(1234);
  h.out.enabled = false;
  h.engine().setAutoBlink(false);
  h.engine().setMicroMovements(false);
  if (cmd1) h.cmd(cmd1);
  if (cmd2) h.cmd(cmd2);
  h.run(settleMs);
  if (fbOut) *fbOut = h.fb;
  if (std::getenv("ROBOTEYES_DIAG")) {
    FrameState fs = h.engine().computeFrame();
    std::printf("    diag %s: gaze %.2f %.2f clamp %.2f L(%.1f,%.1f %.1fx%.1f) R(%.1f,%.1f)\n", cmd1 ? cmd1 : "-",
                h.engine().gaze().x, h.engine().gaze().y, h.engine().lastClampFactor(), fs.eyes[0].cx,
                fs.eyes[0].cy, fs.eyes[0].halfW * 2, fs.eyes[0].halfH * 2, fs.eyes[1].cx, fs.eyes[1].cy);
  }
  return fromFramebuffer(h.fb);
}

struct Box {
  int x0 = W, y0 = H, x1 = -1, y1 = -1;
  int count = 0;
  bool valid() const { return count > 0; }
  float cx() const { return (x0 + x1 + 1) * 0.5f; }
  float cy() const { return (y0 + y1 + 1) * 0.5f; }
  int w() const { return x1 - x0 + 1; }
  int h() const { return y1 - y0 + 1; }
};

Box litBox(const Image& img, int xs, int xe, int threshold) {
  Box b;
  for (int y = 0; y < H; ++y)
    for (int x = xs; x < xe; ++x)
      if (img.maxc(x, y) > threshold) {
        if (x < b.x0) b.x0 = x;
        if (x > b.x1) b.x1 = x;
        if (y < b.y0) b.y0 = y;
        if (y > b.y1) b.y1 = y;
        ++b.count;
      }
  return b;
}

// Column of the dark gap between the two eyes (nearest to the center).
int splitColumn(const Image& img) {
  for (int off = 0; off < 60; ++off) {
    for (int sgn = -1; sgn <= 1; sgn += 2) {
      int x = W / 2 + sgn * off;
      bool dark = true;
      for (int y = 0; y < H && dark; ++y) dark = img.maxc(x, y) <= 20;
      if (dark) return x;
    }
  }
  return W / 2;
}

Box leftEye(const Image& img, int threshold) { return litBox(img, 0, splitColumn(img), threshold); }
Box rightEye(const Image& img, int threshold) { return litBox(img, splitColumn(img), W, threshold); }

void checkClippingAndColor(const Image& img, const char* name) {
  int outside = 0, notBlue = 0;
  const float limit = cfg::kSafeRadius + 1.0f;
  for (int y = 0; y < H; ++y) {
    for (int x = 0; x < W; ++x) {
      const int m = img.maxc(x, y);
      if (m == 0) continue;
      float dx = x + 0.5f - cfg::kDisplayCenterX, dy = y + 0.5f - cfg::kDisplayCenterY;
      if (std::sqrt(dx * dx + dy * dy) > limit) ++outside;
      if (m > 16 && (img.b(x, y) + 4 < img.r(x, y) || img.b(x, y) + 4 < img.g(x, y))) ++notBlue;
    }
  }
  CHECK_MSG(outside == 0, "%s: %d lit pixels outside the safe circle", name, outside);
  CHECK_MSG(notBlue == 0, "%s: %d pixels are not blue", name, notBlue);
}

int asymmetricPixels(const Image& img) {
  int diff = 0;
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W / 2; ++x) {
      int xm = W - 1 - x;
      int d = std::abs(img.r(x, y) - img.r(xm, y)) + std::abs(img.g(x, y) - img.g(xm, y)) +
              std::abs(img.b(x, y) - img.b(xm, y));
      if (d > 24) ++diff;
    }
  return diff;
}

void ensureDir(const std::string& d) { RE_MKDIR(d.c_str()); }

// Compares against the golden image; writes the actual image to the output dir.
void compareGolden(const std::string& name, const std::vector<uint16_t>& fb) {
  ensureDir(tf::outputDir());
  const std::string actual = std::string(tf::outputDir()) + "/" + name + ".png";
  writePngRGB565(actual.c_str(), fb.data(), W, H);
  const std::string golden = std::string(tf::goldenDir()) + "/" + name + ".png";
  if (tf::updateGolden()) {
    ensureDir(tf::goldenDir());
    CHECK_MSG(writePngRGB565(golden.c_str(), fb.data(), W, H), "cannot write %s", golden.c_str());
    std::printf("    updated golden %s\n", golden.c_str());
    return;
  }
  std::vector<uint8_t> ref;
  int w = 0, h = 0;
  if (!readPngRGB(golden.c_str(), ref, w, h)) {
    CHECK_MSG(false, "missing golden image %s (review %s, then run with --update-golden)", golden.c_str(),
              actual.c_str());
    return;
  }
  REQUIRE(w == W && h == H);
  const Image img = fromFramebuffer(fb);
  int bad = 0;
  for (size_t i = 0; i < ref.size(); i += 3) {
    int d = std::abs(ref[i] - img.rgb[i]) + std::abs(ref[i + 1] - img.rgb[i + 1]) + std::abs(ref[i + 2] - img.rgb[i + 2]);
    if (d > 40) ++bad;
  }
  // Tolerance absorbs tiny floating point differences between compilers.
  CHECK_MSG(bad <= W * H / 400, "%s differs from golden in %d pixels (see %s)", name.c_str(), bad, actual.c_str());
}

}  // namespace

TEST_CASE("rendering", visual_all_emotions) {
  for (int i = 0; i < kPublicEmotionCount; ++i) {
    const char* name = emotionName(static_cast<Emotion>(i));
    char cmd[32];
    std::snprintf(cmd, sizeof(cmd), "emo %s", name);
    std::vector<uint16_t> fb;
    Image img = renderState(cmd, nullptr, 1500, &fb);
    checkClippingAndColor(img, name);
    Box left = leftEye(img, 60), right = rightEye(img, 60);
    CHECK_MSG(left.valid() && right.valid(), "%s: both eyes visible", name);
    compareGolden(std::string("emotion_") + name, fb);
  }
}

TEST_CASE("rendering", visual_neutral_geometry_and_symmetry) {
  Image img = renderState(nullptr);
  const Box left = leftEye(img, 128), right = rightEye(img, 128);
  REQUIRE(left.valid() && right.valid());
  const float expectLeftX = cfg::kDisplayCenterX - cfg::kEyeSpacing * 0.5f;
  CHECK_NEAR(left.cx(), expectLeftX, 2.0);
  CHECK_NEAR(right.cx(), cfg::kDisplayCenterX + cfg::kEyeSpacing * 0.5f, 2.0);
  CHECK_NEAR(right.cx() - left.cx(), cfg::kEyeSpacing, 2.0);
  CHECK_NEAR(left.w(), cfg::kEyeWidth, 3.0);
  CHECK_NEAR(left.h(), cfg::kEyeHeight, 3.0);
  CHECK_NEAR(left.cy(), cfg::kDisplayCenterY + cfg::kEyeOffsetY, 2.0);
  CHECK(left.w() == right.w() && left.h() == right.h());
  // Clear gap between the eyes (also no glow touching).
  for (int y = 0; y < H; ++y) CHECK(img.maxc(W / 2, y) == 0 && img.maxc(W / 2 - 1, y) == 0);
  CHECK(asymmetricPixels(img) == 0);
  // Rounded corners: the bounding box corner pixel is dark.
  CHECK(img.maxc(left.x0, left.y0) < 40);
  // The eye interior is fully lit.
  CHECK(img.b(static_cast<int>(left.cx()), static_cast<int>(left.cy())) > 200);
}

TEST_CASE("rendering", visual_symmetric_expressions) {
  const char* sym[] = {"emo happy", "emo sad", "emo angry", "emo tired", "emo surprised", "emo love"};
  for (const char* c : sym) {
    Image img = renderState(c);
    const int lit = litBox(img, 0, W, 20).count;
    const int asym = asymmetricPixels(img);
    CHECK_MSG(asym <= lit / 300, "%s: %d asymmetric pixels of %d lit", c, asym, lit);
  }
  // Suspicious and wink are intentionally asymmetric.
  Image s = renderState("emo suspicious");
  CHECK(asymmetricPixels(s) > 500);
  Image w = renderState("emo wink");
  CHECK(rightEye(w, 60).h() < 16);  // right eye closed
  CHECK(leftEye(w, 60).h() > 80);  // left eye open
}

TEST_CASE("rendering", visual_expression_shapes) {
  const Image n = renderState(nullptr);
  const Box nl = leftEye(n, 128);
  // Happy: ^ arc -> much flatter than neutral, the center is lit only at the
  // top, and the ends of the arc reach further down than its middle.
  {
    Image img = renderState("emo happy");
    Box b = leftEye(img, 128);
    CHECK(b.h() < nl.h() / 2);
    const int cx = static_cast<int>(b.cx());
    int centerBottom = -1, outerBottom = -1;
    for (int y = b.y0; y <= b.y1; ++y) {
      if (img.maxc(cx, y) > 128) centerBottom = y;
      if (img.maxc(b.x0 + 4, y) > 128) outerBottom = y;
    }
    CHECK_MSG(outerBottom > centerBottom + 8, "happy arc: center bottom %d, outer bottom %d", centerBottom,
              outerBottom);
    CHECK(img.maxc(cx, b.y1) < 60);  // below the middle of the arc it is dark
  }
  // Angry: the inner top corner is cut lower than the outer top corner.
  {
    Image img = renderState("emo angry");
    Box b = leftEye(img, 128);
    int topInner = -1, topOuter = -1;
    for (int y = 0; y < H && (topInner < 0 || topOuter < 0); ++y) {
      if (topInner < 0 && img.maxc(b.x1 - 8, y) > 128) topInner = y;
      if (topOuter < 0 && img.maxc(b.x0 + 8, y) > 128) topOuter = y;
    }
    CHECK_MSG(topInner > topOuter + 15, "angry inner %d outer %d", topInner, topOuter);
  }
  // Sad: the outer top corner is lower than the inner one.
  {
    Image img = renderState("emo sad");
    Box b = leftEye(img, 128);
    int topInner = -1, topOuter = -1;
    for (int y = 0; y < H && (topInner < 0 || topOuter < 0); ++y) {
      if (topInner < 0 && img.maxc(b.x1 - 8, y) > 128) topInner = y;
      if (topOuter < 0 && img.maxc(b.x0 + 8, y) > 128) topOuter = y;
    }
    CHECK_MSG(topOuter > topInner + 15, "sad inner %d outer %d", topInner, topOuter);
  }
  // Tired: noticeably shorter than neutral. Surprised: larger.
  CHECK(leftEye(renderState("emo tired"), 128).h() < nl.h() * 0.7);
  {
    Box s = leftEye(renderState("emo surprised"), 128);
    CHECK(s.h() > nl.h() + 8 && s.w() > nl.w() + 6);
  }
  // Love: heart -> top center notch is dark while the lobes are lit, and the bottom is a point.
  {
    Image img = renderState("emo love");
    Box b = leftEye(img, 128);
    const int cx = static_cast<int>(b.cx());
    CHECK(img.maxc(cx, b.y0 + 3) < 60);                    // notch between lobes
    CHECK(img.maxc(cx - b.w() / 4, b.y0 + 6) > 128);       // left lobe
    CHECK(img.maxc(cx + b.w() / 4, b.y0 + 6) > 128);       // right lobe
    CHECK(img.maxc(b.x0 + 4, b.y1 - 4) < 60);              // narrow bottom
  }
}

TEST_CASE("rendering", visual_gaze_directions_and_closed) {
  const Image c = renderState(nullptr);
  const Box cl = leftEye(c, 128);
  struct Dir {
    const char* name;
    const char* cmd;
    int sx, sy;
  };
  const Dir dirs[] = {{"look_left", "look -1 0", -1, 0},        {"look_right", "look 1 0", 1, 0},
                      {"look_up", "look 0 -1", 0, -1},          {"look_down", "look 0 1", 0, 1},
                      {"look_up_left", "look -1 -1", -1, -1},   {"look_up_right", "look 1 -1", 1, -1},
                      {"look_down_left", "look -1 1", -1, 1},   {"look_down_right", "look 1 1", 1, 1}};
  for (const Dir& d : dirs) {
    std::vector<uint16_t> fb;
    Image img = renderState(d.cmd, nullptr, 1500, &fb);
    checkClippingAndColor(img, d.name);
    Box l = leftEye(img, 128);
    if (d.sx != 0) CHECK_MSG((l.cx() - cl.cx()) * d.sx > 10.0f, "%s dx %.1f", d.name, l.cx() - cl.cx());
    if (d.sy != 0) CHECK_MSG((l.cy() - cl.cy()) * d.sy > 8.0f, "%s dy %.1f", d.name, l.cy() - cl.cy());
    compareGolden(d.name, fb);
  }
  // Closed eyes (asleep): thin lines plus Zzz above the right eye.
  std::vector<uint16_t> fb;
  Image img = renderState("sleep", nullptr, cfg::kFallAsleepCloseMs + 2500, &fb);
  checkClippingAndColor(img, "sleeping");
  Box l = leftEye(img, 60);
  CHECK_MSG(l.h() <= static_cast<int>(cfg::kClosedEyeThickness) + 4, "closed eye height %d", l.h());
  compareGolden("eyes_closed", fb);
}

TEST_CASE("rendering", visual_drink_reminder) {
  // Full glass under the eyes with "Trinkpause!" above them; everything
  // stays blue and inside the circle.
  test::SimHarness h(1234);
  h.out.enabled = false;
  h.engine().setAutoBlink(false);
  h.engine().setMicroMovements(false);
  h.run(300);
  h.cmd("drink now");
  if (std::getenv("ROBOTEYES_DIAG")) {  // frames of the whole scene for review
    ensureDir(tf::outputDir());
    const uint32_t at[] = {150, 450, 1200, 2000, 2800};
    uint32_t t = 0;
    for (uint32_t ms : at) {
      h.run(ms - t);
      t = ms;
      const std::string f = std::string(tf::outputDir()) + "/drink_t" + std::to_string(ms) + ".png";
      writePngRGB565(f.c_str(), h.fb.data(), W, H);
    }
    h.run(cfg::kDrinkAppearMs + cfg::kDrinkFillMs + 1500 - t);
  } else {
    h.run(cfg::kDrinkAppearMs + cfg::kDrinkFillMs + 1500);
  }
  REQUIRE(h.app->eyes().drink().phase() == DrinkPhase::Hold);
  Image img = fromFramebuffer(h.fb);
  checkClippingAndColor(img, "drink");
  // the glass sits below the eyes (no overlap), the text above them
  Box glass = litBox(img, 150, 210, 60);
  CHECK(glass.y1 >= static_cast<int>(cfg::kDrinkGlassTop + cfg::kDrinkGlassHeight) - 4);
  const FrameState fs = h.engine().computeFrame();
  for (const EyeFrame& e : fs.eyes)
    CHECK_MSG(e.cy + e.halfH < cfg::kDrinkGlassTop - 4.0f, "eye bottom %.1f reaches the glass", e.cy + e.halfH);
  compareGolden("drink_glass", h.fb);
  // while drinking ("Prost!")
  h.tap(180, 180, 80);
  h.run(cfg::kMultiTapGapMs + cfg::kDrinkSipMs / 2);
  REQUIRE(h.app->eyes().drink().phase() == DrinkPhase::Sip);
  if (std::getenv("ROBOTEYES_DIAG")) {
    const std::string f = std::string(tf::outputDir()) + "/drink_sip.png";
    writePngRGB565(f.c_str(), h.fb.data(), W, H);
  }
  checkClippingAndColor(fromFramebuffer(h.fb), "drink_sip");
}

TEST_CASE("rendering", visual_transitions_are_smooth) {
  // Every frame of every transition from neutral stays valid and moves smoothly.
  for (int i = 1; i < kPublicEmotionCount; ++i) {
    test::SimHarness h(77);
    h.out.enabled = false;
    h.engine().setAutoBlink(false);
    h.engine().setMicroMovements(false);
    h.run(200);
    char cmd[32];
    std::snprintf(cmd, sizeof(cmd), "emo %s", emotionName(static_cast<Emotion>(i)));
    h.cmd(cmd);
    FrameState prev = h.engine().computeFrame();
    float maxJump = 0.0f;
    for (int f = 0; f < 60; ++f) {
      h.run(16);
      FrameState fs = h.engine().computeFrame();
      for (int e = 0; e < 2; ++e) {
        float j = std::fabs(fs.eyes[e].cx - prev.eyes[e].cx) + std::fabs(fs.eyes[e].cy - prev.eyes[e].cy) +
                  std::fabs(fs.eyes[e].halfW - prev.eyes[e].halfW);
        if (emotionPreset(static_cast<Emotion>(i)).face.left.closed < 0.5f &&
            emotionPreset(static_cast<Emotion>(i)).face.right.closed < 0.5f)
          j += std::fabs(fs.eyes[e].halfH - prev.eyes[e].halfH);
        if (j > maxJump) maxJump = j;
      }
      prev = fs;
    }
    CHECK_MSG(maxJump < 16.0f, "%s: max per-frame change %.1f px", emotionName(static_cast<Emotion>(i)), maxJump);
    Image img = fromFramebuffer(h.fb);
    checkClippingAndColor(img, emotionName(static_cast<Emotion>(i)));
  }
}

namespace {
// Runs the job immediately: same code path as the ESP32's second core.
struct InlineWorker : IWorker {
  int jobs = 0;
  void start(void (*fn)(void*), void* ctx) override {
    ++jobs;
    fn(ctx);
  }
  void wait() override {}
};
}  // namespace

TEST_CASE("rendering", visual_split_rendering_matches_single_core) {
  InlineWorker worker;
  std::vector<uint16_t> a(static_cast<size_t>(W) * H), b(static_cast<size_t>(W) * H);
  for (int i = 0; i < kPublicEmotionCount; ++i) {
    Random rng(5);
    EyesEngine engine(rng);
    engine.setAutoBlink(false);
    engine.setMicroMovements(false);
    engine.setEmotion(static_cast<Emotion>(i), 1.0f, 0);
    engine.update(1500);
    const FrameState fs = engine.computeFrame();
    Canvas ca(a.data(), W, H), cbv(b.data(), W, H);
    EyeRenderer single, split;
    split.setWorker(&worker);
    single.render(ca, fs, ca.bounds());
    split.render(cbv, fs, cbv.bounds());
    CHECK_MSG(a == b, "%s: split rendering differs from single-core rendering", emotionName(static_cast<Emotion>(i)));
    CHECK(single.lastStats().pixelsEvaluated == split.lastStats().pixelsEvaluated);
  }
  CHECK(worker.jobs > 0);
}
