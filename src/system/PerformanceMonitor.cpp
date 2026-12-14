#include "PerformanceMonitor.h"

namespace re {

void PerformanceMonitor::reset(uint64_t nowUs) {
  *this = PerformanceMonitor{};
  startUs_ = nowUs;
  windowStartUs_ = nowUs;
}

void PerformanceMonitor::frameStart(uint64_t nowUs) {
  if (frames_ == 0 && startUs_ == 0) {
    startUs_ = nowUs;
    windowStartUs_ = nowUs;
  }
  prevFrameStartUs_ = frameStartUs_;
  frameStartUs_ = nowUs;
  if (prevFrameStartUs_ != 0) frameIntervalUs_ = static_cast<float>(nowUs - prevFrameStartUs_);
  ++frames_;
  ++windowFrames_;
  const uint64_t windowUs = nowUs - windowStartUs_;
  if (windowUs >= 1000000ULL) {
    currentFps_ = static_cast<float>(windowFrames_) * 1000000.0f / static_cast<float>(windowUs);
    // The first window includes startup; ignore it for the minimum.
    if (windowStartUs_ != startUs_) {
      if (minFps_ < 0.0f || currentFps_ < minFps_) minFps_ = currentFps_;
    }
    windowStartUs_ = nowUs;
    windowFrames_ = 0;
  }
}

void PerformanceMonitor::renderDone(uint64_t nowUs) {
  renderEndUs_ = nowUs;
  renderUs_ = static_cast<float>(nowUs - frameStartUs_);
  avgRenderUs_ = avgRenderUs_ == 0.0f ? renderUs_ : avgRenderUs_ * 0.95f + renderUs_ * 0.05f;
  if (renderUs_ > maxRenderUs_) maxRenderUs_ = renderUs_;
}

void PerformanceMonitor::frameEnd(uint64_t nowUs, bool presented) {
  presentUs_ = presented ? static_cast<float>(nowUs - renderEndUs_) : 0.0f;
  if (presented) ++presented_;
}

float PerformanceMonitor::averageFps() const {
  if (frames_ < 2 || frameStartUs_ <= startUs_) return currentFps_;
  return static_cast<float>(frames_ - 1) * 1000000.0f / static_cast<float>(frameStartUs_ - startUs_);
}

}  // namespace re
