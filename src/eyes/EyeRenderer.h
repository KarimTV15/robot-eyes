// Procedural software renderer for the eyes.
//
// Every eye is a signed distance field (rounded rectangle / heart morph,
// ^-cut for happy, two eyelid half-planes). Pixels are anti-aliased from the
// distance value and get a soft glow outside the edge. To keep the ESP32-S3
// fast, the eye area is processed in 8x8 tiles: tiles that are fully inside
// are filled directly and tiles that are fully outside are skipped, so the
// expensive per-pixel evaluation only runs along the edges.
#pragma once

#include "../common/Canvas.h"
#include "../common/IWorker.h"
#include "EyeShape.h"

namespace re {

struct ZGlyph {
  float x = 0.0f;
  float y = 0.0f;
  float size = 0.0f;
  float alpha = 0.0f;
};

// Positions of the three sleeping "Z" characters for the given frame.
// Writes up to 3 glyphs and returns the conservative bounds.
Rect zzzLayout(const FrameState& fs, ZGlyph out[3]);

struct RenderStats {
  int tilesSolid = 0;
  int tilesEdge = 0;
  int tilesSkipped = 0;
  int pixelsEvaluated = 0;
};

class EyeRenderer {
 public:
  // Renders the frame into the canvas, limited to 'region'. The region is
  // first cleared to the background color. Pixels outside the round display
  // are always left as background.
  void render(Canvas& canvas, const FrameState& fs, const Rect& region);

  const RenderStats& lastStats() const { return stats_; }

  // Optional second core: the left eye is then drawn there in parallel
  // (only when the two eye areas do not overlap). Null = sequential.
  void setWorker(IWorker* worker) { worker_ = worker; }

 private:
  static constexpr int kMaxRows = 360;
  // Per-eye scratch tables (no allocation per frame; one set per core).
  struct Scratch {
    uint16_t lut[256] = {};
    uint16_t solid[kMaxRows] = {};
    float shade[kMaxRows] = {};
    RenderStats stats;
  };
  struct EyeJob {
    EyeRenderer* self;
    Canvas* canvas;
    const EyeFrame* eye;
    Rect area;
    Scratch* scratch;
  };
  static void runEyeJob(void* ctx);

  void renderEye(Canvas& canvas, const EyeFrame& eye, const Rect& area, Scratch& sc);
  void renderZzz(Canvas& canvas, const FrameState& fs, const Rect& area);
  void applyCircleMask(Canvas& canvas, const Rect& region);

  RenderStats stats_;
  Scratch scratch_[2];
  IWorker* worker_ = nullptr;
};

// Signed distance of a screen pixel to an eye (exposed for tests).
float eyeDistance(const EyeFrame& eye, float px, float py);

}  // namespace re
