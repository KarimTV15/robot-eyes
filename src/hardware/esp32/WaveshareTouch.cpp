#include "WaveshareTouch.h"

#include "Esp32Board.h"
#include "hardware_config.h"

namespace re {

namespace {
// CST816 registers (CST816S datasheet register map; see HARDWARE_REFERENCE.md).
constexpr uint8_t kRegGesture = 0x01;   // followed by finger count, X hi/lo, Y hi/lo
constexpr uint8_t kRegChipId = 0xA7;
constexpr uint8_t kRegDisAutoSleep = 0xFE;
}  // namespace

bool WaveshareTouch::readRegs(uint8_t reg, uint8_t* buf, size_t len) {
  wire_->beginTransmission(static_cast<uint8_t>(hw::kTouchAddr));
  wire_->write(reg);
  if (wire_->endTransmission(false) != 0) return false;
  if (wire_->requestFrom(static_cast<int>(hw::kTouchAddr), static_cast<int>(len)) != static_cast<int>(len)) return false;
  for (size_t i = 0; i < len; ++i) buf[i] = static_cast<uint8_t>(wire_->read());
  return true;
}

bool WaveshareTouch::writeReg(uint8_t reg, uint8_t value) {
  wire_->beginTransmission(static_cast<uint8_t>(hw::kTouchAddr));
  wire_->write(reg);
  wire_->write(value);
  return wire_->endTransmission() == 0;
}

bool WaveshareTouch::begin() {
  wire_ = &board_.touchBus();
  pinMode(hw::kTouchInt, INPUT_PULLUP);
  board_.resetTouch();
  uint8_t id = 0;
  if (!readRegs(kRegChipId, &id, 1)) {
    Serial.println("[touch] CST816 not responding at 0x15");
    return false;
  }
  chipId_ = id;
  // Keep the controller awake so polling always gets an answer. (CST816S
  // register; harmless if the variant ignores it.)
  writeReg(kRegDisAutoSleep, 0x01);
  Serial.printf("[touch] CST816 chip id 0x%02X\n", id);
  return true;
}

TouchSample WaveshareTouch::read() {
  if (!wire_) return last_;
  uint8_t d[6];
  if (!readRegs(kRegGesture, d, sizeof(d))) {
    ++errors_;
    last_.pressed = false;  // a failed read is treated as "not touched"
    return last_;
  }
  fingers_ = d[1] & 0x0F;
  rawX_ = ((d[2] & 0x0F) << 8) | d[3];
  rawY_ = ((d[4] & 0x0F) << 8) | d[5];
  last_.pressed = fingers_ > 0;
  if (last_.pressed) {
    // The Waveshare demo uses no axis swap or mirroring; rotation/mirroring
    // for other mounting orientations is applied by TouchTransform (config.h).
    int x = rawX_ * 360 / hw::kTouchRawWidth;
    int y = rawY_ * 360 / hw::kTouchRawHeight;
    last_.x = static_cast<int16_t>(x < 0 ? 0 : (x > 359 ? 359 : x));
    last_.y = static_cast<int16_t>(y < 0 ? 0 : (y > 359 ? 359 : y));
  }
  return last_;
}

}  // namespace re
