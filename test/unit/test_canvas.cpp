#include <cstdio>
#include <string>
#include <vector>

#include "common/Canvas.h"
#include "hardware/desktop/DesktopPlatform.h"
#include "test_framework.h"

using namespace re;

TEST_CASE("unit", rgb565_pack_unpack) {
  uint8_t r, g, b;
  unpackRGB565(packRGB565(255, 255, 255), r, g, b);
  CHECK(r == 255 && g == 255 && b == 255);
  unpackRGB565(packRGB565(0, 0, 0), r, g, b);
  CHECK(r == 0 && g == 0 && b == 0);
  unpackRGB565(packRGB565(30, 150, 255), r, g, b);
  CHECK(std::abs(r - 30) <= 8 && std::abs(g - 150) <= 4 && b == 255);
  CHECK(toRGB565(Color{2.0f, -1.0f, 0.5f}) == packRGB565(255, 0, 128));
}

TEST_CASE("unit", canvas_drawing_is_clipped) {
  std::vector<uint16_t> px(20 * 10, 0);
  Canvas c(px.data(), 20, 10);
  c.fillRect(Rect{-5, -5, 3, 3}, 0xFFFF);
  CHECK(c.get(0, 0) == 0xFFFF && c.get(2, 2) == 0xFFFF && c.get(3, 3) == 0);
  c.drawLine(-100, 5, 100, 5, 0x1234);  // must not write out of bounds
  CHECK(c.get(10, 5) == 0x1234);
  c.drawText(0, 0, "HI 9?", 0xF800);
  c.maxBlend(19, 9, 10, 10, 10);
  c.maxBlend(25, 25, 255, 255, 255);  // ignored
  CHECK(Canvas::textWidth("AB", 1) == 11);
}

TEST_CASE("unit", png_roundtrip) {
  std::vector<uint16_t> px(17 * 9);
  for (size_t i = 0; i < px.size(); ++i) px[i] = static_cast<uint16_t>(i * 977u);
  std::string path = std::string(tf::outputDir()) + "/png_roundtrip.png";
  std::remove(path.c_str());
  // The output dir may not exist yet for this first test; fall back to cwd.
  if (!writePngRGB565(path.c_str(), px.data(), 17, 9)) {
    path = "png_roundtrip.png";
    REQUIRE(writePngRGB565(path.c_str(), px.data(), 17, 9));
  }
  std::vector<uint8_t> rgb;
  int w = 0, h = 0;
  REQUIRE(readPngRGB(path.c_str(), rgb, w, h));
  CHECK(w == 17 && h == 9);
  for (size_t i = 0; i < px.size(); ++i) {
    uint8_t r, g, b;
    unpackRGB565(px[i], r, g, b);
    CHECK(rgb[i * 3] == r && rgb[i * 3 + 1] == g && rgb[i * 3 + 2] == b);
  }
  std::remove(path.c_str());
}
