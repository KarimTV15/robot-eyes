// Runs IFileStore writes on a background FreeRTOS task, so a LittleFS write
// of the task list (up to ~0.4 s for a full list on the 1.85C) never stalls
// the render loop. Reads and the synchronous writeAtomic (boot only) go
// straight to the wrapped store; they must not overlap a running write.
#pragma once

#include <atomic>

#include "todo/TodoStorage.h"

namespace re {

class AsyncFileStore : public IFileStore {
 public:
  explicit AsyncFileStore(IFileStore& inner) : inner_(inner) {}
  // Starts the worker task (core 0, low priority). Without it, writes are
  // done synchronously.
  bool begin();

  bool read(const char* name, uint8_t* buffer, size_t capacity, size_t& length) override;
  bool writeAtomic(const char* name, const uint8_t* data, size_t length) override;
  int beginWriteAtomic(const char* name, const uint8_t* data, size_t length) override;
  int pollWrite() override { return result_.load(); }

  uint32_t lastWriteMs() const { return lastWriteMs_.load(); }

 private:
  static void taskMain(void* self);

  IFileStore& inner_;
  void* task_ = nullptr;
  const char* name_ = nullptr;
  const uint8_t* data_ = nullptr;
  size_t length_ = 0;
  std::atomic<int> result_{1};
  std::atomic<uint32_t> lastWriteMs_{0};
};

}  // namespace re
