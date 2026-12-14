#include "Esp32Board.h"

#include "hardware_config.h"

namespace re {

// --------------------------------------------------------------- TCA9554 --
bool Tca9554::readReg(uint8_t reg, uint8_t& value) {
  wire_->beginTransmission(addr_);
  wire_->write(reg);
  if (wire_->endTransmission(false) != 0) return false;
  if (wire_->requestFrom(static_cast<int>(addr_), 1) != 1) return false;
  value = static_cast<uint8_t>(wire_->read());
  return true;
}

bool Tca9554::writeReg(uint8_t reg, uint8_t value) {
  wire_->beginTransmission(addr_);
  wire_->write(reg);
  wire_->write(value);
  return wire_->endTransmission() == 0;
}

bool Tca9554::begin(TwoWire& wire, uint8_t address) {
  wire_ = &wire;
  addr_ = address;
  uint8_t cfg = 0;
  ok_ = readReg(kRegConfig, cfg);
  return ok_;
}

bool Tca9554::setOutputMode(uint8_t exio) {
  if (!ok_ || exio < 1 || exio > 8) return false;
  uint8_t cfg = 0xFF;
  if (!readReg(kRegConfig, cfg)) return false;
  cfg = static_cast<uint8_t>(cfg & ~(1u << (exio - 1)));
  return writeReg(kRegConfig, cfg);
}

bool Tca9554::write(uint8_t exio, bool high) {
  if (!ok_ || exio < 1 || exio > 8) return false;
  uint8_t out = 0;
  if (!readReg(kRegOutput, out)) return false;
  const uint8_t bit = static_cast<uint8_t>(1u << (exio - 1));
  out = high ? static_cast<uint8_t>(out | bit) : static_cast<uint8_t>(out & ~bit);
  return writeReg(kRegOutput, out);
}

// ----------------------------------------------------------------- board --
TwoWire& Esp32Board::touchBus() { return hw::kTouchSharesMainBus ? Wire : Wire1; }

bool Esp32Board::begin() {
  Wire.begin(hw::kI2cSda, hw::kI2cScl, static_cast<uint32_t>(hw::kI2cHz));
  if (!hw::kTouchSharesMainBus) {
    Wire1.begin(hw::kTouchSda, hw::kTouchScl, static_cast<uint32_t>(hw::kTouchI2cHz));
  }
  if (!tca_.begin(Wire, static_cast<uint8_t>(hw::kTca9554Addr))) {
    Serial.println("[board] TCA9554 IO expander not found at 0x20");
    return false;
  }
  // Only the two reset lines are switched to outputs; other EXIO pins are
  // left untouched (they may be interrupt inputs of other peripherals).
  tca_.write(hw::kLcdRstExio, true);
  tca_.write(hw::kTouchRstExio, true);
  tca_.setOutputMode(hw::kLcdRstExio);
  tca_.setOutputMode(hw::kTouchRstExio);
  return true;
}

void Esp32Board::resetLcd() {
  // Same timing as the Waveshare demo: 10 ms low, then 50 ms wait.
  tca_.write(hw::kLcdRstExio, false);
  delay(10);
  tca_.write(hw::kLcdRstExio, true);
  delay(50);
}

void Esp32Board::resetTouch() {
  tca_.write(hw::kTouchRstExio, false);
  delay(10);
  tca_.write(hw::kTouchRstExio, true);
  delay(50);
}

void Esp32Board::scanBus(TwoWire& bus, const char* name) {
  Serial.printf("[i2c] scanning %s:", name);
  int found = 0;
  for (uint8_t a = 1; a < 127; ++a) {
    bus.beginTransmission(a);
    if (bus.endTransmission() == 0) {
      Serial.printf(" 0x%02X", a);
      ++found;
    }
  }
  Serial.printf("%s\n", found ? "" : " (none)");
}

}  // namespace re
