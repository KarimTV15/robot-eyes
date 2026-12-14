// ITouch for the CST816 capacitive touch controller (I2C 0x15).
#pragma once

#include <Arduino.h>
#include <Wire.h>

#include "../../common/ITouch.h"

namespace re {

class Esp32Board;

class WaveshareTouch : public ITouch {
 public:
  explicit WaveshareTouch(Esp32Board& board) : board_(board) {}

  bool begin();
  TouchSample read() override;

  // Raw values of the last read (for the hardware test).
  int rawX() const { return rawX_; }
  int rawY() const { return rawY_; }
  uint8_t fingers() const { return fingers_; }
  uint8_t chipId() const { return chipId_; }
  uint32_t errorCount() const { return errors_; }

 private:
  bool readRegs(uint8_t reg, uint8_t* buf, size_t len);
  bool writeReg(uint8_t reg, uint8_t value);

  Esp32Board& board_;
  TwoWire* wire_ = nullptr;
  TouchSample last_;
  int rawX_ = 0, rawY_ = 0;
  uint8_t fingers_ = 0;
  uint8_t chipId_ = 0;
  uint32_t errors_ = 0;
};

}  // namespace re
