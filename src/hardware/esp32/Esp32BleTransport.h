// BLE GATT server of the robot (BLE_PROTOCOL.md section 1), built on the BLE
// library of Arduino-ESP32 core 4.0. The library calls its handlers on the
// BLE host task; they only copy events into a FreeRTOS queue. poll() runs on
// the main loop and feeds them to the platform-independent RobotLink, so all
// sync logic stays single-threaded and identical to the emulator and tests.
#pragma once

#include <cstddef>
#include <cstdint>

#include "sync/RobotLink.h"

namespace re {

class Esp32BleTransport : public IBleTx {
 public:
  explicit Esp32BleTransport(RobotLink& link) : link_(link) {}

  // Starts the BLE stack, GATT service, security and advertising.
  bool begin();
  // Drains queued BLE events into the RobotLink. Call every loop iteration.
  void poll(uint32_t nowMs);

  // IBleTx
  bool notifyAck(const uint8_t* frame, size_t len) override;
  void setStatus(const uint8_t* value, size_t len, bool notify) override;
  void setInfo(const char* json, size_t len) override;

  bool started() const { return started_; }
  uint32_t droppedEvents() const;
  // Removes all bonds (serial command "ble forget").
  bool forgetBonds();
  // Number of stored bonds (paired phones) in NVS.
  int bondCount() const;
  bool fastAdvertising() const { return fastAdv_; }

 private:
  bool startAdvertising(bool fast);

  RobotLink& link_;
  bool started_ = false;
  bool fastAdv_ = true;
  // Advertising again while a phone is connected (slow interval): an iPhone
  // linked from Settings > Bluetooth keeps the link, and Bluefy only finds
  // devices that advertise. iOS reuses the existing link for Bluefy.
  bool advWhileConnected_ = false;
};

}  // namespace re
