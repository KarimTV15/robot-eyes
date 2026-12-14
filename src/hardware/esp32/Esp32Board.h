// Board-level helpers for the Waveshare ESP32-S3-Touch-LCD-1.85(C):
// I2C buses and the TCA9554 IO expander that drives the LCD and touch resets.
#pragma once

#include <Arduino.h>
#include <Wire.h>

namespace re {

class Tca9554 {
 public:
  static constexpr uint8_t kRegInput = 0x00;
  static constexpr uint8_t kRegOutput = 0x01;
  static constexpr uint8_t kRegPolarity = 0x02;
  static constexpr uint8_t kRegConfig = 0x03;  // 1 = input, 0 = output

  bool begin(TwoWire& wire, uint8_t address);
  bool present() const { return ok_; }
  // exio: 1..8 as in the Waveshare documentation (EXIO1 = bit 0).
  bool setOutputMode(uint8_t exio);
  bool write(uint8_t exio, bool high);

 private:
  bool readReg(uint8_t reg, uint8_t& value);
  bool writeReg(uint8_t reg, uint8_t value);

  TwoWire* wire_ = nullptr;
  uint8_t addr_ = 0;
  bool ok_ = false;
};

class Esp32Board {
 public:
  // Starts the I2C bus(es) and the IO expander. Returns false if the
  // TCA9554 does not answer (then the LCD/touch resets cannot be driven).
  bool begin();

  // Pulse the LCD reset (EXIO2) and the touch reset (EXIO1).
  void resetLcd();
  void resetTouch();

  TwoWire& mainBus() { return Wire; }
  TwoWire& touchBus();
  Tca9554& expander() { return tca_; }

  // Print every responding I2C address on a bus to Serial.
  static void scanBus(TwoWire& bus, const char* name);

 private:
  Tca9554 tca_;
};

}  // namespace re
