// Simulated BLE link and a simulated iPhone (phone side of BLE_PROTOCOL.md)
// for the desktop emulator and the tests. The phone logic mirrors the
// TypeScript SyncEngine of the iPhone app. Fixed capacity, no heap.
#pragma once

#include <cstddef>
#include <cstdint>

#include "../../protocol/FrameCodec.h"
#include "../../sync/RobotLink.h"
#include "../../todo/TodoModel.h"

namespace re {

// One frame in flight.
struct SimFrame {
  uint8_t ch = 0;  // 0 command, 1 data (phone -> robot) / 2 ack (robot -> phone)
  uint16_t len = 0;
  uint8_t data[proto::kMaxFrameSize];
};

class SimFrameQueue {
 public:
  static constexpr int kCap = 512;
  bool push(uint8_t ch, const uint8_t* d, size_t n);
  bool pop(SimFrame& out);
  void clear() { head_ = tail_ = count_ = 0; }
  int size() const { return count_; }

 private:
  SimFrame q_[kCap];
  int head_ = 0, tail_ = 0, count_ = 0;
};

// Robot-side transport of the simulated link (implements IBleTx).
class SimBleLink : public IBleTx {
 public:
  explicit SimBleLink(RobotLink& robot) : robot_(robot) { robot_.setTransport(this); }

  bool notifyAck(const uint8_t* frame, size_t len) override;
  void setStatus(const uint8_t* value, size_t len, bool notify) override;
  void setInfo(const char* json, size_t len) override;

  // Phone side API
  bool connected() const { return connected_; }
  bool canWrite() const { return connected_ && toRobot_.size() < SimFrameQueue::kCap; }
  void connect(uint16_t mtu, uint32_t nowMs);
  void disconnect(uint32_t nowMs);
  void subscribe(uint32_t nowMs) { robot_.onSubscribe(true, nowMs); }
  bool write(uint8_t ch, const uint8_t* frame, size_t len);  // queued, delivered by pump()
  bool takeNotification(SimFrame& out) { return toPhone_.pop(out); }
  const char* info() const { return info_; }
  const uint8_t* status() const { return status_; }
  uint32_t statusNotifications() const { return statusNotifies_; }

  // Deliver up to maxFrames queued phone writes to the robot.
  void pump(uint32_t nowMs, int maxFrames);

  // Fault injection (phone -> robot direction).
  void dropFrames(int n) { dropNext_ = n; }
  void corruptNextFrame() { corruptNext_ = true; }
  // Disconnect after n more delivered frames (simulates leaving range).
  void cutAfter(int n) { cutAfter_ = n; }

 private:
  RobotLink& robot_;
  SimFrameQueue toRobot_;
  SimFrameQueue toPhone_;
  bool connected_ = false;
  char info_[256] = {};
  uint8_t status_[proto::kStatusSize] = {};
  uint32_t statusNotifies_ = 0;
  int dropNext_ = 0;
  bool corruptNext_ = false;
  int cutAfter_ = -1;
};

struct PhoneTask {
  char id[proto::kIdLength + 1] = {};
  char title[proto::kMaxTitleBytes + 1] = {};
  bool completed = false;
  TaskPriority priority = TaskPriority::Normal;
  int64_t dueDate = 0;
  int64_t createdAt = 0;
  int64_t updatedAt = 0;
  int64_t deletedAt = 0;
  uint32_t rev = 0;
  int64_t editedAt = 0;  // last edit made on the phone (robot changes keep it)
};

enum class PhoneSyncState : uint8_t {
  Disconnected,
  AwaitHello,
  AwaitChanges,
  AwaitChangesAck,
  AwaitDataAck,
  AwaitArtAck,  // a cover was sent
  Idle,
  Error,
};
const char* phoneSyncStateName(PhoneSyncState s);

struct PhoneStats {
  uint32_t snapshots = 0;
  uint32_t deltas = 0;
  uint32_t confirms = 0;
  uint32_t retries = 0;
  uint32_t nacks = 0;
  uint32_t appliedRobotChanges = 0;
  uint32_t rejectedRobotChanges = 0;
  uint32_t syncs = 0;
  uint32_t coversSent = 0;   // acknowledged by the robot
  uint32_t coversStale = 0;  // acknowledged, but the track had changed
};

// How the simulated phone answers nowPlaying (covers are generated test
// patterns - never real artwork - and only exist in the simulation).
enum class SimCoverMode : uint8_t { Off, TestPattern, NotFound };

class SimPhone {
 public:
  static constexpr int kMaxTasks = 150;
  static constexpr int64_t kEpochBase = 1797240000000LL;  // 2026-12 in unix ms

  explicit SimPhone(uint32_t seed);

  // ---- local database (each change bumps the revision, schedules sync) ----
  int64_t unixNow(uint32_t nowMs) const { return kEpochBase + nowMs; }
  int addTask(const char* title, TaskPriority p, int64_t due, uint32_t nowMs);
  bool setCompleted(const char* id, bool completed, uint32_t nowMs);
  bool editTitle(const char* id, const char* title, uint32_t nowMs);
  bool deleteTask(const char* id, uint32_t nowMs);
  void deleteAll(uint32_t nowMs);
  void loadSample(uint32_t nowMs);
  void loadMany(int n, uint32_t nowMs);
  int liveCount() const;
  const PhoneTask* find(const char* id) const;
  const PhoneTask& task(int i) const { return tasks_[i]; }
  int taskCount() const { return count_; }
  // Pick a live task deterministically (for scripted edits).
  const PhoneTask* pick(uint32_t r) const;
  // Simulates reinstalling the app (new database id, empty task list).
  void reinstall(uint32_t nowMs);

  // ---- link ----
  void connect(SimBleLink& link, uint16_t mtu, uint32_t nowMs);
  void disconnect(uint32_t nowMs);
  void update(uint32_t nowMs);
  bool connected() const { return link_ != nullptr; }
  PhoneSyncState syncState() const { return state_; }
  bool inSync() const { return state_ == PhoneSyncState::Idle && !dirty_ && lastSyncOk_; }
  uint32_t revision() const { return revision_; }
  uint32_t ackedRevision() const { return ackedRevision_; }
  const char* lastError() const { return lastError_; }
  const PhoneStats& stats() const { return stats_; }
  void setDebounceMs(uint32_t ms) { debounceMs_ = ms; }
  void setCoverMode(SimCoverMode m) { coverMode_ = m; }
  SimCoverMode coverMode() const { return coverMode_; }
  uint32_t lastNowPlayingKey() const { return npKey_; }
  // The generated test cover for a key (what the robot should then show).
  static uint16_t testPixel(uint32_t key, int x, int y);

 private:
  void markDirty(uint32_t nowMs);
  uint32_t bump() { return ++revision_; }
  void newId(char* out);
  bool sendCommand(const char* json, size_t len, uint32_t nowMs);
  bool sendData(const char* json, size_t len, uint32_t nowMs);
  void sendMessage(uint8_t ch, size_t len, uint32_t nowMs);
  void startSync(uint32_t nowMs);
  void sendDataUpdate(uint32_t nowMs, bool forceSnapshot);
  void sendCover(uint32_t nowMs);
  void onMessage(const char* json, size_t len, uint32_t nowMs);
  void applyChanges(const proto::JsonView& root, uint32_t nowMs);
  void fail(const char* why, uint32_t nowMs);
  void compactTombstones();
  size_t writeTask(proto::JsonWriter& w, const PhoneTask& t) const;

  uint32_t rng_;
  PhoneTask tasks_[kMaxTasks];
  int count_ = 0;
  uint32_t revision_ = 0;
  char syncId_[proto::kIdLength + 1] = {};
  char clientId_[proto::kIdLength + 1] = {};
  // per-robot sync cursor (single robot)
  char robotStoreId_[17] = {};
  uint32_t ackedRevision_ = 0;
  bool hasAcked_ = false;

  SimBleLink* link_ = nullptr;
  uint16_t mtu_ = 23;
  PhoneSyncState state_ = PhoneSyncState::Disconnected;
  bool dirty_ = false;
  uint32_t dirtySinceMs_ = 0;
  uint32_t debounceMs_ = 400;
  bool changesWanted_ = false;
  bool lastSyncOk_ = false;
  const char* lastError_ = "";
  PhoneStats stats_;

  // outgoing message
  char msg_[proto::kMaxMessageSize];
  size_t msgLen_ = 0;
  uint32_t errorSinceMs_ = 0;
  proto::FrameEncoder enc_;
  uint8_t encCh_ = 0;
  uint8_t tx_ = 0;
  bool sending_ = false;
  uint32_t awaitSinceMs_ = 0;
  int attempts_ = 0;
  uint32_t pendingSentRevision_ = 0;
  bool pendingSnapshot_ = false;
  // incoming
  uint8_t rx_[proto::kMaxReplySize];
  proto::FrameAssembler asm_;
  // last robot hello
  char robotSyncId_[proto::kIdLength + 1] = {};
  uint32_t robotRevision_ = 0;
  int robotPending_ = 0;
  // covers
  SimCoverMode coverMode_ = SimCoverMode::Off;
  uint32_t npKey_ = 0;        // last nowPlaying key from the robot
  uint32_t coverWanted_ = 0;  // key the robot still needs
};

}  // namespace re
