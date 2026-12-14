#pragma once

#include "Canvas.h"
#include "Types.h"

namespace re {

// A display that can show (part of) a full-size RGB565 canvas.
class IDisplay {
 public:
  virtual ~IDisplay() = default;
  virtual int width() const = 0;
  virtual int height() const = 0;
  // Transfer the given region of the canvas to the screen.
  virtual void present(const Canvas& canvas, const Rect& region) = 0;
};

}  // namespace re
