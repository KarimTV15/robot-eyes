// Frame timing statistics (FPS, frame time, render / present time).
#pragma once

#include <cstdint>

namespace re {

class PerformanceMonitor {
 public:
  void reset(uint64_t nowUs);

  void frameStart(uint64_t nowUs);
  void renderDone(uint64_t nowUs);
  void frameEnd(uint64_t nowUs, bool presented);

  float currentFps() const { return currentFps_; }
  float averageFps() const;
  float minFps() const { return minFps_ < 0.0f ? currentFps_ : minFps_; }
  float frameTimeMs() const { return frameIntervalUs_ / 1000.0f; }
  float renderTimeMs() const { return renderUs_ / 1000.0f; }
  float presentTimeMs() const { return presentUs_ / 1000.0f; }
  float avgRenderTimeMs() const { return avgRenderUs_ / 1000.0f; }
  float maxRenderTimeMs() const { return maxRenderUs_ / 1000.0f; }
  uint32_t frames() const { return frames_; }
  uint32_t presentedFrames() const { return presented_; }

 private:
  uint64_t startUs_ = 0;
  uint64_t frameStartUs_ = 0;
  uint64_t prevFrameStartUs_ = 0;
  uint64_t renderEndUs_ = 0;
  uint64_t windowStartUs_ = 0;
  uint32_t windowFrames_ = 0;
  uint32_t frames_ = 0;
  uint32_t presented_ = 0;
  float currentFps_ = 0.0f;
  float minFps_ = -1.0f;
  float frameIntervalUs_ = 0.0f;
  float renderUs_ = 0.0f;
  float presentUs_ = 0.0f;
  float avgRenderUs_ = 0.0f;
  float maxRenderUs_ = 0.0f;
};

}  // namespace re
