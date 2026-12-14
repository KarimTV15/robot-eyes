// Robot To-Do BLE protocol constants (protocol version 1).
// Must match app/src/protocol/constants.ts - see BLE_PROTOCOL.md.
#pragma once

#include <cstddef>
#include <cstdint>

namespace proto {

constexpr int kProtocolVersion = 1;
constexpr const char* kProtocolName = "robot-todo";
constexpr const char* kFirmwareVersion = "0.2.0";
constexpr const char* kDeviceName = "Robot Eyes";

// GATT service and characteristics.
constexpr const char* kServiceUuid = "3edaad80-ace2-497b-ab8b-9959133dda93";
constexpr const char* kInfoUuid = "3188717f-9b60-47fc-aeea-55e3a8ad9ee1";
constexpr const char* kCommandUuid = "ad110415-eefe-47f6-a7ea-f9c7aaf20107";
constexpr const char* kDataUuid = "109d3399-df3a-4cf9-90ae-fd64fe4c5a39";
constexpr const char* kAckUuid = "d4485a7a-95ad-4e1e-abeb-0104a36f9269";
constexpr const char* kStatusUuid = "62174baa-e4fb-44d0-be1d-a4e574bfe5a5";

// Framing.
constexpr uint8_t kFrameMagic = 0xB1;
constexpr size_t kFirstHeaderSize = 12;
constexpr size_t kNextHeaderSize = 4;
constexpr size_t kMinFrameSize = 20;    // ATT_MTU 23 - 3
constexpr size_t kMaxFrameSize = 244;   // configurable upper bound
constexpr size_t kMaxMessageSize = 32768;
constexpr size_t kMaxCommandSize = 2048;
constexpr size_t kMaxReplySize = 12288;  // largest robot -> phone message ("changes")
constexpr uint32_t kReassemblyTimeoutMs = 4000;

// Data limits.
constexpr int kMaxTasks = 100;
constexpr int kMaxTitleBytes = 120;
constexpr int kMaxPendingChanges = 64;
constexpr int kIdLength = 36;  // canonical UUID string

// Robot-side behaviour.
constexpr uint32_t kSaveDebounceMs = 500;  // persist robot-side toggles after this quiet time
constexpr int kStatusSize = 8;

}  // namespace proto
