#include "TodoModel.h"

#include <cstring>

namespace re {

const char* priorityName(TaskPriority p) {
  switch (p) {
    case TaskPriority::Low: return "low";
    case TaskPriority::High: return "high";
    default: return "normal";
  }
}

bool priorityFromName(const char* s, TaskPriority& out) {
  if (!s) return false;
  if (std::strcmp(s, "low") == 0) out = TaskPriority::Low;
  else if (std::strcmp(s, "normal") == 0) out = TaskPriority::Normal;
  else if (std::strcmp(s, "high") == 0) out = TaskPriority::High;
  else return false;
  return true;
}

bool isValidTaskId(const char* id) {
  if (!id || std::strlen(id) != static_cast<size_t>(proto::kIdLength)) return false;
  for (int i = 0; i < proto::kIdLength; ++i) {
    char c = id[i];
    if (i == 8 || i == 13 || i == 18 || i == 23) {
      if (c != '-') return false;
    } else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
      return false;
    }
  }
  return true;
}

int TodoState::find(const char* id) const {
  for (int i = 0; i < count; ++i)
    if (std::strcmp(tasks[i].id, id) == 0) return i;
  return -1;
}

bool TodoState::upsert(const TodoTask& t) {
  int i = find(t.id);
  if (i >= 0) {
    tasks[i] = t;
    return true;
  }
  if (count >= proto::kMaxTasks) return false;
  tasks[count++] = t;
  return true;
}

bool TodoState::remove(const char* id) {
  int i = find(id);
  if (i < 0) return false;
  for (int k = i; k + 1 < count; ++k) tasks[k] = tasks[k + 1];
  --count;
  return true;
}

int TodoState::activeCount() const {
  int n = 0;
  for (int i = 0; i < count; ++i) n += tasks[i].completed ? 0 : 1;
  return n;
}

void TodoState::overlayPending() {
  for (int i = 0; i < pendingCount; ++i) {
    const TodoChange& c = pending[i];
    int k = find(c.id);
    if (k >= 0 && tasks[k].editedAt == c.baseEditedAt) tasks[k].completed = c.completed;
  }
}

bool TodoState::recordToggle(const char* id, int64_t changedAt) {
  int k = find(id);
  if (k < 0) return false;
  TodoTask& t = tasks[k];
  t.completed = !t.completed;
  // One entry per task: an existing pending change is updated in place and
  // gets a new seq. It is never cancelled locally, because the old value may
  // already be on its way to the iPhone; the new seq makes sure the final
  // value follows (BLE_PROTOCOL.md section 8).
  for (int i = 0; i < pendingCount; ++i) {
    if (std::strcmp(pending[i].id, id) == 0) {
      TodoChange c = pending[i];
      c.completed = t.completed;
      c.changedAt = changedAt;
      c.baseEditedAt = t.editedAt;
      c.seq = nextChangeSeq++;
      for (int j = i; j + 1 < pendingCount; ++j) pending[j] = pending[j + 1];  // keep seq order
      pending[pendingCount - 1] = c;
      return true;
    }
  }
  if (pendingCount >= proto::kMaxPendingChanges) {
    // Queue full: drop the oldest change (documented limit).
    for (int j = 0; j + 1 < pendingCount; ++j) pending[j] = pending[j + 1];
    --pendingCount;
  }
  TodoChange& c = pending[pendingCount++];
  c = TodoChange{};
  c.seq = nextChangeSeq++;
  std::memcpy(c.id, t.id, sizeof(c.id));
  c.completed = t.completed;
  c.changedAt = changedAt;
  c.baseEditedAt = t.editedAt;
  return true;
}

int TodoState::ackPending(uint32_t upTo) {
  int w = 0, removed = 0;
  for (int i = 0; i < pendingCount; ++i) {
    if (pending[i].seq <= upTo) {
      ++removed;
      continue;
    }
    pending[w++] = pending[i];
  }
  pendingCount = static_cast<uint16_t>(w);
  return removed;
}

namespace {

// Case-insensitive ASCII compare for titles (UTF-8 bytes compared as-is).
int titleCompare(const char* a, const char* b) {
  for (;; ++a, ++b) {
    unsigned char ca = static_cast<unsigned char>(*a), cb = static_cast<unsigned char>(*b);
    if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca + 32);
    if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb + 32);
    if (ca != cb || ca == 0) return ca - cb;
  }
}

bool before(const TodoTask& a, const TodoTask& b) {
  if (a.completed != b.completed) return !a.completed;
  if (!a.completed) {
    if (a.priority != b.priority) return a.priority > b.priority;
    const bool ad = a.dueDate != 0, bd = b.dueDate != 0;
    if (ad != bd) return ad;
    if (ad && a.dueDate != b.dueDate) return a.dueDate < b.dueDate;
    int c = titleCompare(a.title, b.title);
    if (c != 0) return c < 0;
  } else if (a.updatedAt != b.updatedAt) {
    return a.updatedAt > b.updatedAt;
  }
  return std::strcmp(a.id, b.id) < 0;  // total order -> deterministic
}

}  // namespace

int sortForDisplay(const TodoState& state, uint8_t* order, int cap) {
  int n = state.count < cap ? state.count : cap;
  for (int i = 0; i < n; ++i) order[i] = static_cast<uint8_t>(i);
  // Insertion sort: n <= 100, runs only when the list changes.
  for (int i = 1; i < n; ++i) {
    uint8_t v = order[i];
    int j = i - 1;
    while (j >= 0 && before(state.tasks[v], state.tasks[order[j]])) {
      order[j + 1] = order[j];
      --j;
    }
    order[j + 1] = v;
  }
  return n;
}

}  // namespace re
