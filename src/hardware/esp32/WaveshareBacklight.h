// IBacklight: LEDC PWM on GPIO5 (5 kHz, 13 bit, like the Waveshare demo).
#pragma once

#include <Arduino.h>

#include "../../common/IBacklight.h"

namespace re {

class WaveshareBacklight : public IBacklight {
 public:
  void begin();
  void setLevel(float level) override;
  float level() const override { return level_; }

 private:
  float level_ = 0.0f;
  bool started_ = false;
};

}  // namespace re
