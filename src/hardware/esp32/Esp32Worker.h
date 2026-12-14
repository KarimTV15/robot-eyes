// IWorker on the ESP32-S3's other core (core 0; the Arduino loop runs on 1).
#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "common/IWorker.h"

namespace re {

class Esp32Worker : public IWorker {
 public:
  // Starts the worker task; false if it could not be created.
  bool begin();
  void start(void (*fn)(void*), void* ctx) override;
  void wait() override;

 private:
  static void taskMain(void* arg);

  TaskHandle_t task_ = nullptr;
  SemaphoreHandle_t done_ = nullptr;
  StaticSemaphore_t doneBuf_;
  void (*fn_)(void*) = nullptr;
  void* ctx_ = nullptr;
  bool busy_ = false;
};

}  // namespace re
