// Robot-side to-do model: fixed capacity, no heap. The robot stores the
// projection of the iPhone's tasks it needs for display (BLE_PROTOCOL.md 5.1)
// plus the queue of changes made on the robot that still have to reach the
// iPhone.
#pragma once

#include <cstddef>
#include <cstdint>

#include "protocol_config.h"

namespace re {

enum class TaskPriority : uint8_t { Low = 0, Normal = 1, High = 2 };

const char* priorityName(TaskPriority p);
bool priorityFromName(const char* s, TaskPriority& out);

struct TodoTask {
  char id[proto::kIdLength + 1] = {};
  char title[proto::kMaxTitleBytes + 1] = {};
  bool completed = false;
  TaskPriority priority = TaskPriority::Normal;
  int64_t dueDate = 0;    // unix ms, 0 = none
  int64_t updatedAt = 0;  // unix ms (set by the iPhone)
  int64_t editedAt = 0;   // unix ms of the last edit made on the iPhone (robot changes keep it)
};

// A completion toggle made on the robot, waiting for the iPhone.
struct TodoChange {
  uint32_t seq = 0;
  char id[proto::kIdLength + 1] = {};
  bool completed = false;
  int64_t changedAt = 0;      // robot's estimate of unix ms (0 = unknown)
  int64_t baseEditedAt = 0;  // task.editedAt the robot knew
};

struct TodoState {
  char storeId[17] = {};                 // random id of this robot's storage
  char syncId[proto::kIdLength + 1] = {};  // iPhone database id of the snapshot
  uint32_t revision = 0;                 // iPhone revision of the snapshot
  bool hasSnapshot = false;
  uint16_t count = 0;
  TodoTask tasks[proto::kMaxTasks];
  uint32_t nextChangeSeq = 1;
  uint16_t pendingCount = 0;
  TodoChange pending[proto::kMaxPendingChanges];

  void clearTasks() { count = 0; }
  // Reset in place (the struct is large; never create temporaries of it on
  // the ESP32 task stack).
  void reset() {
    storeId[0] = '\0';
    syncId[0] = '\0';
    revision = 0;
    hasSnapshot = false;
    count = 0;
    nextChangeSeq = 1;
    pendingCount = 0;
  }
  int find(const char* id) const;
  // Insert or replace by id. Returns false if full.
  bool upsert(const TodoTask& t);
  bool remove(const char* id);
  int activeCount() const;
  // Re-apply pending robot changes whose base still matches (protocol 8.5).
  void overlayPending();
  // Record a robot-side toggle. Returns false if the task does not exist.
  bool recordToggle(const char* id, int64_t changedAt);
  // Drop pending changes with seq <= upTo. Returns number removed.
  int ackPending(uint32_t upTo);
};

// Valid canonical UUID string (8-4-4-4-12 hex)?
bool isValidTaskId(const char* id);

// Display order: active tasks first (high priority, then by due date, then
// by title), then completed ones (most recently updated first). Writes
// indices into order[]; returns the number written (= state.count).
int sortForDisplay(const TodoState& state, uint8_t* order, int cap);

}  // namespace re
