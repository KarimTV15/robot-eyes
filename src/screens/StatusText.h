// German status texts shared by the robot's screens (connection, sync age).
#pragma once

#include <cstddef>
#include <cstdint>

#include "../common/Types.h"
#include "../sync/RobotLink.h"

namespace re {

// "gerade eben", "vor 5 Min.", "vor 2 Std.", "vor 3 Tagen".
void formatAgo(uint32_t ageMs, char* out, size_t cap);

struct SyncStatus {
  char text[48] = {};
  Color dot{};
  bool active = false;  // dot not dimmed (connected / syncing / synced / error)
  uint8_t dotAlpha = 255;
  bool pulsing = false;
};
// The one-line connection / sync state (link may be null).
SyncStatus syncStatus(const RobotLink* link, uint32_t nowMs);

}  // namespace re
