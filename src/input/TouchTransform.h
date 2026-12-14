// Maps raw touch coordinates into display coordinates (rotation + mirror).
#pragma once

#include "../common/Types.h"

namespace re {

struct TouchTransform {
  int rotation = 0;  // 0, 90, 180, 270 (clockwise)
  bool mirrorX = false;
  bool mirrorY = false;
  int width = 360;
  int height = 360;

  TouchSample apply(const TouchSample& in) const {
    TouchSample out = in;
    int x = in.x, y = in.y;
    const int w = width, h = height;
    switch (((rotation % 360) + 360) % 360) {
      case 90: {
        int nx = (h - 1) - y;
        y = x;
        x = nx;
        break;
      }
      case 180:
        x = (w - 1) - x;
        y = (h - 1) - y;
        break;
      case 270: {
        int nx = y;
        y = (w - 1) - x;
        x = nx;
        break;
      }
      default: break;
    }
    if (mirrorX) x = (w - 1) - x;
    if (mirrorY) y = (h - 1) - y;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x > w - 1) x = w - 1;
    if (y > h - 1) y = h - 1;
    out.x = static_cast<int16_t>(x);
    out.y = static_cast<int16_t>(y);
    return out;
  }
};

}  // namespace re
