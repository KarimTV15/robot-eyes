#include "Esp32Worker.h"

namespace re {

namespace {
// Below the NimBLE host task, so Bluetooth is never starved by rendering;
// above the idle task. Rendering half a frame takes a few milliseconds.
constexpr UBaseType_t kPriority = 2;
constexpr uint32_t kStackBytes = 4096;
constexpr BaseType_t kCore = 0;
}  // namespace

bool Esp32Worker::begin() {
  done_ = xSemaphoreCreateBinaryStatic(&doneBuf_);
  if (!done_) return false;
  return xTaskCreatePinnedToCore(&Esp32Worker::taskMain, "render1", kStackBytes, this, kPriority, &task_, kCore) ==
         pdPASS;
}

void Esp32Worker::start(void (*fn)(void*), void* ctx) {
  fn_ = fn;
  ctx_ = ctx;
  busy_ = true;
  xTaskNotifyGive(task_);
}

void Esp32Worker::wait() {
  if (!busy_) return;
  xSemaphoreTake(done_, portMAX_DELAY);
  busy_ = false;
}

void Esp32Worker::taskMain(void* arg) {
  auto* self = static_cast<Esp32Worker*>(arg);
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    self->fn_(self->ctx_);
    xSemaphoreGive(self->done_);
  }
}

}  // namespace re
