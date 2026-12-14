#include "AsyncFileStore.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace re {

bool AsyncFileStore::begin() {
  TaskHandle_t h = nullptr;
  // Core 0 is shared with the BLE host; priority 1 keeps both it and the
  // render helper ahead of the flash write.
  if (xTaskCreatePinnedToCore(taskMain, "todo-save", 6144, this, 1, &h, 0) != pdPASS) return false;
  task_ = h;
  return true;
}

void AsyncFileStore::taskMain(void* arg) {
  auto* self = static_cast<AsyncFileStore*>(arg);
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    const uint32_t t0 = millis();
    const bool ok = self->inner_.writeAtomic(self->name_, self->data_, self->length_);
    self->lastWriteMs_.store(millis() - t0);
    self->result_.store(ok ? 1 : 0);  // publishes the result to the main loop
  }
}

bool AsyncFileStore::read(const char* name, uint8_t* buffer, size_t capacity, size_t& length) {
  return inner_.read(name, buffer, capacity, length);
}

bool AsyncFileStore::writeAtomic(const char* name, const uint8_t* data, size_t length) {
  return inner_.writeAtomic(name, data, length);
}

int AsyncFileStore::beginWriteAtomic(const char* name, const uint8_t* data, size_t length) {
  if (!task_ || result_.load() < 0) return writeAtomic(name, data, length) ? 1 : 0;
  name_ = name;
  data_ = data;
  length_ = length;
  result_.store(-1);
  xTaskNotifyGive(static_cast<TaskHandle_t>(task_));
  return -1;
}

}  // namespace re
