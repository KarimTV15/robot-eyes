// Virtual BLE robot for the web app (development only).
//
// Browsers cannot talk to a simulated BLE peripheral, so the emulator exposes
// its GATT service over a WebSocket on 127.0.0.1 instead. Each WebSocket
// message is one GATT operation (connect, read, write-with-response,
// subscribe, notification). Behind it runs the unchanged RobotLink, so the web
// app's protocol and sync code is exercised exactly as over real BLE.
// The device announces itself as a simulator; the web app shows that clearly.
//
// Wire format: binary messages, byte 0 = opcode (BLE_PROTOCOL.md section 11).
#pragma once

#include <cstddef>
#include <cstdint>

#include "../../sync/RobotLink.h"

namespace re {

namespace wsop {
// client -> emulator
constexpr uint8_t kConnect = 0x01;    // [u16 attMtu]
constexpr uint8_t kDisconnect = 0x02;
constexpr uint8_t kRead = 0x03;       // [u8 chr]
constexpr uint8_t kWrite = 0x04;      // [u8 chr][u16 reqId][frame...]
constexpr uint8_t kSubscribe = 0x05;  // [u8 chr][u8 on]
constexpr uint8_t kFault = 0x06;      // [utf-8 json] test faults
// emulator -> client
constexpr uint8_t kDevice = 0x80;        // [utf-8 json] advertisement on open
constexpr uint8_t kConnected = 0x81;     // [u16 attMtu]
constexpr uint8_t kNotify = 0x82;        // [u8 chr][value...]
constexpr uint8_t kValue = 0x83;         // [u8 chr][value...]
constexpr uint8_t kWriteResult = 0x84;   // [u16 reqId][u8 ok]
constexpr uint8_t kSubscribed = 0x85;    // [u8 chr][u8 on]
constexpr uint8_t kDisconnected = 0x86;  // peripheral dropped the link
constexpr uint8_t kFaultResult = 0x87;   // [utf-8 json]
}  // namespace wsop

// Characteristic ids on the wire.
enum class WsChr : uint8_t { Info = 0, Status = 1, Command = 2, Data = 3, Ack = 4 };

// Faults the bridge applies to incoming writes (also settable from tests).
struct WsFaults {
  int dropFrames = 0;      // next n writes are acknowledged but never reach the robot
  bool corruptNext = false;  // flip a byte in the next write
  int cutAfter = -1;       // drop the connection after n more writes
  bool duplicateNext = false;  // deliver the next write twice
};

class WsBridge : public IBleTx {
 public:
  explicit WsBridge(RobotLink& robot) : robot_(robot) {}
  ~WsBridge() override;

  bool listen(uint16_t port);  // 127.0.0.1 only
  // Accepts clients, reads and handles messages, pushes queued notifications.
  void poll(uint32_t nowMs);

  bool clientOpen() const { return client_ >= 0 && handshakeDone_; }
  bool bleConnected() const { return bleConnected_; }
  uint16_t port() const { return port_; }
  WsFaults& faults() { return faults_; }
  // Peripheral-side disconnect (emulator key / fault).
  void dropLink(uint32_t nowMs);

  // Called by the emulator when the robot "reboots" (fault "restart").
  void (*onRestart)(void* ctx, uint32_t nowMs) = nullptr;
  void* restartCtx = nullptr;

  // IBleTx
  bool notifyAck(const uint8_t* frame, size_t len) override;
  void setStatus(const uint8_t* value, size_t len, bool notify) override;
  void setInfo(const char* json, size_t len) override;

 private:
  void acceptClient();
  void closeClient(uint32_t nowMs);
  bool readSocket();
  bool tryHandshake();
  void parseFrames(uint32_t nowMs);
  void handleMessage(const uint8_t* msg, size_t len, uint32_t nowMs);
  void handleFault(const char* json, size_t len, uint32_t nowMs);
  bool sendMessage(const uint8_t* payload, size_t len, uint8_t wsOpcode = 0x2);
  bool sendRaw(const uint8_t* data, size_t len);
  void sendDevice();

  RobotLink& robot_;
  long long listen_ = -1;
  long long client_ = -1;
  uint16_t port_ = 0;
  bool handshakeDone_ = false;
  bool bleConnected_ = false;
  bool ackSubscribed_ = false;
  bool statusSubscribed_ = false;
  WsFaults faults_;

  uint8_t in_[64 * 1024] = {};
  size_t inLen_ = 0;
  uint8_t out_[20 * 1024] = {};
  uint8_t info_[256] = {};
  size_t infoLen_ = 0;
  uint8_t status_[16] = {};
  size_t statusLen_ = 0;
};

}  // namespace re
