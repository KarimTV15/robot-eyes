// "bench" serial command: times the pieces of one eyes frame on the real
// board (PERFORMANCE_REPORT.md). Diagnostic only; runs synchronously and
// stalls the animation for about a second.
#include "Esp32Bench.h"

#include <Arduino.h>
#include <esp_heap_caps.h>

#include <cmath>

#include "common/Random.h"
#include "config.h"
#include "eyes/EyeGeometry.h"
#include "eyes/EyeRenderer.h"
#include "eyes/EyesEngine.h"

namespace re {

namespace {

template <typename F>
float timeUs(int n, F&& f) {
  const uint32_t t0 = micros();
  for (int i = 0; i < n; ++i) f();
  return static_cast<float>(micros() - t0) / static_cast<float>(n);
}

}  // namespace

void runBench(IDisplay& display, uint16_t* framebuffer) {
#ifdef __OPTIMIZE_SIZE__
  Serial.println("[bench] compiled with -Os");
#else
  Serial.println("[bench] compiled for speed (no -Os)");
#endif
  // Static: EyeRenderer (~5 KB scratch) and the engine would overflow the
  // 8 KB loop task stack.
  static Random rng(1);
  static EyesEngine engine(rng);
  engine.update(1000);
  const FrameState fs = engine.computeFrame();
  Rect eyes = Rect::unite(fs.eyes[0].bounds, fs.eyes[1].bounds);
  eyes = Rect::intersect(eyes, Rect{0, 0, cfg::kDisplayWidth, cfg::kDisplayHeight});
  Serial.printf("[bench] eye region %dx%d at %d,%d\n", eyes.width(), eyes.height(), eyes.x0, eyes.y0);

  Canvas ps(framebuffer, cfg::kDisplayWidth, cfg::kDisplayHeight);
  static EyeRenderer r;
  const Rect full = ps.bounds();
  Serial.printf("[bench] fill full PSRAM canvas: %.0f us\n", timeUs(10, [&] { ps.fillRect(full, 0); }));
  Serial.printf("[bench] render eyes into PSRAM: %.0f us\n", timeUs(10, [&] { r.render(ps, fs, eyes); }));
  const RenderStats st = r.lastStats();
  Serial.printf("[bench]   tiles solid %d edge %d skipped %d, pixels evaluated %d\n", st.tilesSolid, st.tilesEdge,
                st.tilesSkipped, st.pixelsEvaluated);

  // Same render into internal RAM: the canvas pointer is shifted so that only
  // the eye rows (inside the buffer) are ever touched.
  const size_t rows = static_cast<size_t>(eyes.height());
  auto* buf = static_cast<uint16_t*>(
      heap_caps_malloc(rows * cfg::kDisplayWidth * sizeof(uint16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  if (buf) {
    Canvas in(buf - eyes.y0 * cfg::kDisplayWidth, cfg::kDisplayWidth, cfg::kDisplayHeight);
    Serial.printf("[bench] render eyes into internal RAM: %.0f us\n", timeUs(10, [&] { r.render(in, fs, eyes); }));
    heap_caps_free(buf);
  } else {
    Serial.println("[bench] no internal RAM for the comparison");
  }
  r.render(ps, fs, full);
  Serial.printf("[bench] present full screen: %.0f us\n", timeUs(5, [&] { display.present(ps, full); }));
  Serial.printf("[bench] present eye region: %.0f us\n", timeUs(5, [&] { display.present(ps, eyes); }));
  volatile float acc = 0.0f;
  volatile float vin = 1234.5f;
  Serial.printf("[bench] 100k std::sqrt(float): %.0f us\n", timeUs(1, [&] {
    float a = vin;
    for (int i = 0; i < 100000; ++i) a = std::sqrt(a + 1.0f);
    acc += a;
  }));
  Serial.printf("[bench] 100k float divisions: %.0f us\n", timeUs(1, [&] {
    float a = vin;
    for (int i = 0; i < 100000; ++i) a = 1000.0f / (a + 1.0f);
    acc += a;
  }));
  Serial.printf("[bench] 100k float mul-add: %.0f us\n", timeUs(1, [&] {
    float a = vin;
    for (int i = 0; i < 100000; ++i) a = a * 0.999f + 0.5f;
    acc += a;
  }));
  Serial.printf("[bench] 100k sdRoundBox: %.0f us\n", timeUs(1, [&] {
    float a = 0.0f;
    for (int i = 0; i < 100000; ++i) a += geom::sdRoundBox(static_cast<float>(i & 127) - 64.0f, 50.0f, 41.0f, 56.0f, 24.0f);
    acc += a;
  }));
  Serial.printf("[bench] 100k maxBlend (internal): %.0f us\n", timeUs(1, [&] {
    static uint16_t px[64 * 64];
    Canvas c(px, 64, 64);
    for (int i = 0; i < 100000; ++i) c.maxBlend(i & 63, (i >> 6) & 63, 30, 150, 255);
  }));
  Serial.printf("[bench] 100k sdf evaluations: %.0f us\n",
                timeUs(1, [&] {
                  for (int i = 0; i < 100000; ++i) acc += eyeDistance(fs.eyes[0], 100.0f + (i & 63), 150.0f);
                }));
}

}  // namespace re
