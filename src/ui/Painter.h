// Anti-aliased UI primitives on the shared RGB565 Canvas (signed distance
// fields, like the eye renderer). Every primitive respects a clip rectangle
// and an optional circular clip (the round display).
#pragma once

#include <cstdint>

#include "../common/Canvas.h"
#include "../common/Types.h"

namespace re {

class Painter {
 public:
  explicit Painter(Canvas& c) : c_(c), clip_(c.bounds()) {}

  void setClip(const Rect& r) { clip_ = Rect::intersect(r, c_.bounds()); }
  const Rect& clip() const { return clip_; }
  // Pixels farther than radius from (cx, cy) are never touched.
  void setCircleClip(float cx, float cy, float radius) {
    ccx_ = cx;
    ccy_ = cy;
    cr_ = radius;
  }
  // Vertical fade: alpha falls to 0 over `size` px at the top/bottom of the
  // band [y0, y1) (used for the edges of the scrolling list).
  void setVerticalFade(int y0, int y1, int size) { setVerticalFade(y0, y1, size, size); }
  // Separate fade lengths for the top and the bottom edge (0 = hard edge).
  void setVerticalFade(int y0, int y1, int topSize, int bottomSize) {
    fadeY0_ = y0;
    fadeY1_ = y1;
    fadeTop_ = topSize;
    fadeBottom_ = bottomSize;
    fadeSize_ = topSize > bottomSize ? topSize : bottomSize;
  }
  void clearVerticalFade() { fadeSize_ = fadeTop_ = fadeBottom_ = 0; }

  void fillRect(const Rect& r, Color color, uint8_t alpha = 255);
  void fillRoundRect(float x, float y, float w, float h, float radius, Color color, uint8_t alpha = 255);
  void strokeRoundRect(float x, float y, float w, float h, float radius, float thickness, Color color,
                       uint8_t alpha = 255);
  void fillCircle(float cx, float cy, float r, Color color, uint8_t alpha = 255);
  // Filled triangle (any winding).
  void fillTriangle(float ax, float ay, float bx, float by, float cx, float cy, Color color, uint8_t alpha = 255);
  void strokeCircle(float cx, float cy, float r, float thickness, Color color, uint8_t alpha = 255);
  void line(float x0, float y0, float x1, float y1, float thickness, Color color, uint8_t alpha = 255);
  // Arc of a ring centred on (cx, cy), from angle a0 to a1 (radians, 0 = +x,
  // clockwise on screen), with round caps.
  void arc(float cx, float cy, float r, float a0, float a1, float thickness, Color color, uint8_t alpha = 255);

  // Blend a single pixel with coverage (0..1) and alpha (0..255).
  void blend(int x, int y, Color color, float coverage, uint8_t alpha);
  // Copies a w x h RGB565 image with rounded corners (anti-aliased edge).
  // Inner rows are plain copies: cheap enough for every frame.
  void image565(int x, int y, int w, int h, const uint16_t* px, float radius);
  // Effective alpha factor (0..1) at a given row from the vertical fade.
  float fadeAt(int y) const;

 private:
  // Colour prepared once per primitive.
  struct Ink {
    int r, g, b;
    uint16_t packed;
  };
  // Per-row state: alpha incl. the vertical fade, and the x range (pixel
  // centres) that lies fully inside the circular clip.
  struct Row {
    float a;
    float in0, in1;
    float dy2;
    bool clip;
  };
  static Ink ink(Color c);
  bool rowSetup(int y, uint8_t alpha, Row& r) const;
  void put(int x, int y, const Row& r, const Ink& ink, float coverage);
  void fillSpan(int x0, int x1, int y, const Row& r, const Ink& ink);  // full coverage, [x0, x1]

  // Any shape: the SDF is evaluated for every pixel of the box.
  template <typename Sdf>
  void fillSdf(int x0, int y0, int x1, int y1, Color color, uint8_t alpha, Sdf sdf);
  // Convex shapes: per row only the edges are evaluated, the inside is filled.
  template <typename Sdf>
  void fillConvex(int x0, int y0, int x1, int y1, Color color, uint8_t alpha, Sdf sdf);

  Canvas& c_;
  Rect clip_;
  float ccx_ = 0, ccy_ = 0, cr_ = -1.0f;
  int fadeY0_ = 0, fadeY1_ = 0, fadeSize_ = 0, fadeTop_ = 0, fadeBottom_ = 0;
};

}  // namespace re
