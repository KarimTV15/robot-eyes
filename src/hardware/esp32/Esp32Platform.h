// Small ESP32 platform services: clock, Serial output, memory information.
#pragma once

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>
#include <esp_timer.h>

#include "../../common/IClock.h"
#include "../../common/IOutput.h"

namespace re {

class Esp32Clock : public IClock {
 public:
  uint32_t millis() const override { return ::millis(); }
  uint64_t micros() const override { return static_cast<uint64_t>(esp_timer_get_time()); }
};

class SerialOutput : public IOutput {
 public:
  void write(const char* text) override { Serial.print(text); }
};

class Esp32SystemInfo : public ISystemInfo {
 public:
  explicit Esp32SystemInfo(const void* framebuffer) : fb_(framebuffer) {}

  MemoryInfo memory() const override {
    MemoryInfo m;
    m.available = true;
    m.psramTotal = ESP.getPsramSize();
    m.psramFree = ESP.getFreePsram();
    m.heapFree = ESP.getFreeHeap();
    m.heapMinFree = ESP.getMinFreeHeap();
    m.framebufferInPsram = fb_ != nullptr && esp_ptr_external_ram(fb_);
    return m;
  }
  const char* platformName() const override { return "ESP32-S3 (Waveshare 1.85\" round)"; }

 private:
  const void* fb_;
};

}  // namespace re
