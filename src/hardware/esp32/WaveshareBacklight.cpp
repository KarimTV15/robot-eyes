#include "WaveshareBacklight.h"

#include <esp_arduino_version.h>

#include "hardware_config.h"

namespace re {

namespace {
constexpr int kChannel = 0;  // only used by the Arduino-ESP32 2.x API
constexpr uint32_t kMaxDuty = (1u << hw::kBacklightPwmBits) - 1u;
}  // namespace

void WaveshareBacklight::begin() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  if (!ledcAttach(hw::kBacklightPin, hw::kBacklightPwmHz, hw::kBacklightPwmBits))
    Serial.printf("[backlight] PWM setup FAILED (%d Hz, %d bit)\n", hw::kBacklightPwmHz, hw::kBacklightPwmBits);
#else
  ledcSetup(kChannel, hw::kBacklightPwmHz, hw::kBacklightPwmBits);
  ledcAttachPin(hw::kBacklightPin, kChannel);
#endif
  started_ = true;
  setLevel(0.0f);
}

void WaveshareBacklight::setLevel(float level) {
  if (level < 0.0f) level = 0.0f;
  if (level > 1.0f) level = 1.0f;
  level_ = level;
  if (!started_) return;
  const uint32_t duty = static_cast<uint32_t>(level * static_cast<float>(kMaxDuty) + 0.5f);
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(hw::kBacklightPin, duty);
#else
  ledcWrite(kChannel, duty);
#endif
}

}  // namespace re
