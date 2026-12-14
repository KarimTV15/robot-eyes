// A second CPU core for splitting one frame's rendering (optional).
//
// The ESP32-S3 has two cores; the eyes renderer gives one eye to the worker
// and draws the other itself. The desktop build has no worker and renders
// sequentially, with identical pixels.
#pragma once

namespace re {

class IWorker {
 public:
  virtual ~IWorker() = default;
  // Runs fn(ctx) on the other core. Only one job at a time.
  virtual void start(void (*fn)(void*), void* ctx) = 0;
  // Blocks until the job started last has finished.
  virtual void wait() = 0;
};

}  // namespace re
