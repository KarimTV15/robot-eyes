// End-to-end synchronization: simulated iPhone <-> simulated BLE link <->
// RobotLink (the same engine the ESP32 firmware runs).
#include <cstring>
#include <memory>
#include <string>

#include "hardware/desktop/SimBle.h"
#include "protocol/Json.h"
#include "sync/RobotLink.h"
#include "test_framework.h"

using namespace re;

namespace {

struct World {
  MemoryFileStore store;
  std::unique_ptr<RobotLinkMemory> mem;
  std::unique_ptr<RobotLink> robot;
  std::unique_ptr<SimBleLink> link;
  SimPhone phone{0xC0FFEEu};
  uint32_t now = 1000;
  bool robotLoadOk = true;

  World() { restartRobot(); }

  void restartRobot() {
    if (link && link->connected()) link->disconnect(now);
    link.reset();
    robot.reset();
    mem = std::make_unique<RobotLinkMemory>();
    robot = std::make_unique<RobotLink>(*mem, store);
    robotLoadOk = robot->begin(now, 0xABCDEF01u);
    link = std::make_unique<SimBleLink>(*robot);
  }

  void step(uint32_t dt = 10) {
    now += dt;
    link->pump(now, 64);
    robot->update(now);
    phone.update(now);
  }
  void run(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 10) step();
  }
  void connect(uint16_t mtu = 185) { phone.connect(*link, mtu, now); }
  // Runs until the phone is idle and in sync (or the time runs out).
  bool syncWithin(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 10) {
      step();
      if (phone.inSync()) return true;
    }
    return phone.inSync();
  }

  // Robot content equals the phone's live tasks?
  bool robotMatchesPhone() const {
    const TodoState& s = robot->state();
    if (s.count != phone.liveCount()) return false;
    for (int i = 0; i < phone.taskCount(); ++i) {
      const PhoneTask& p = phone.task(i);
      if (p.deletedAt) continue;
      int k = s.find(p.id);
      if (k < 0) return false;
      const TodoTask& t = s.tasks[k];
      if (std::strcmp(t.title, p.title) != 0 || t.completed != p.completed || t.priority != p.priority ||
          t.dueDate != p.dueDate || t.updatedAt != p.updatedAt || t.editedAt != p.editedAt)
        return false;
    }
    return true;
  }
};

std::unique_ptr<World> makeWorld() { return std::make_unique<World>(); }

// Minimal phone used to send hand-made messages to the robot.
struct RawTx : IBleTx {
  uint8_t rx[proto::kMaxReplySize];
  proto::FrameAssembler as{rx, sizeof(rx)};
  std::string last;
  int replies = 0;
  bool notifyAck(const uint8_t* f, size_t n) override {
    if (as.feed(f, n, 0) == proto::FeedResult::Complete) {
      last.assign(reinterpret_cast<const char*>(as.data()), as.length());
      ++replies;
    }
    return true;
  }
  void setStatus(const uint8_t*, size_t, bool) override {}
  void setInfo(const char*, size_t) override {}
};

void sendRaw(RobotLink& r, LinkChannel ch, const std::string& msg, uint8_t tx, uint32_t now) {
  proto::FrameEncoder enc;
  enc.begin(reinterpret_cast<const uint8_t*>(msg.data()), msg.size(), tx, 20);
  uint8_t f[proto::kMaxFrameSize];
  while (size_t n = enc.next(f)) r.onWrite(ch, f, n, now);
}

bool replyIs(const std::string& reply, const char* type, const char* code = nullptr) {
  proto::JsonView v = proto::jsonParse(reply.data(), reply.size());
  proto::JsonView t;
  if (!v.valid() || !v.get("type", t) || !t.equals(type)) return false;
  if (!code) return true;
  proto::JsonView c;
  return v.get("code", c) && c.equals(code);
}

std::string taskJson(int i, const char* extra = "") {
  char buf[256];
  std::snprintf(buf, sizeof(buf),
                R"({"id":"00000000-0000-4000-8000-%012d","title":"T%d","completed":false,"priority":"normal",)"
                R"("dueDate":null,"updatedAt":%d,"deletedAt":null%s})",
                i, i, 1000 + i, extra);
  return buf;
}

std::string snapshotJson(int n, int revision = 5) {
  std::string s = R"({"type":"snapshot","syncId":"aaaaaaaa-0000-4000-8000-000000000001","revision":)" +
                  std::to_string(revision) + R"(,"tasks":[)";
  for (int i = 0; i < n; ++i) s += (i ? "," : "") + taskJson(i);
  return s + "]}";
}

}  // namespace

TEST_CASE("integration", sync_initial_snapshot) {
  auto w = makeWorld();
  w->phone.loadSample(w->now);
  CHECK(w->robot->indicator() == SyncIndicator::Offline);
  w->connect();
  CHECK(w->syncWithin(3000));
  CHECK(w->robotMatchesPhone());
  CHECK(w->phone.stats().snapshots == 1);
  CHECK(w->robot->indicator() == SyncIndicator::Synced);
  CHECK(w->robot->state().hasSnapshot);
  CHECK(w->robot->hasTime());
  CHECK(w->robot->tzOffsetMinutes() == 60);
  // the UTF-8 title made it through intact
  bool cafe = false;
  for (int i = 0; i < w->robot->state().count; ++i)
    cafe |= std::strcmp(w->robot->state().tasks[i].title, "Mit Tom im Caf\xC3\xA9 treffen") == 0;
  CHECK(cafe);
}

TEST_CASE("integration", sync_incremental_delta_with_deletion) {
  auto w = makeWorld();
  w->phone.loadSample(w->now);
  w->connect();
  REQUIRE(w->syncWithin(3000));
  const PhoneTask* a = w->phone.pick(1);
  const PhoneTask* b = w->phone.pick(4);
  REQUIRE(a && b && a != b);
  std::string aId = a->id, bId = b->id;
  w->phone.addTask("New from phone", TaskPriority::High, 0, w->now);
  w->phone.setCompleted(aId.c_str(), true, w->now);
  w->phone.deleteTask(bId.c_str(), w->now);
  CHECK(w->syncWithin(3000));
  CHECK(w->robotMatchesPhone());
  CHECK(w->robot->state().find(bId.c_str()) < 0);
  CHECK(w->phone.stats().snapshots == 1);
  CHECK(w->phone.stats().deltas == 1);
}

TEST_CASE("integration", sync_reconnect_without_changes_sends_confirm_only) {
  auto w = makeWorld();
  w->phone.loadSample(w->now);
  w->connect();
  REQUIRE(w->syncWithin(3000));
  w->phone.disconnect(w->now);
  w->run(500);
  CHECK(w->robot->indicator() == SyncIndicator::Offline);
  CHECK(w->robot->state().count == w->phone.liveCount());  // list stays while offline
  const uint32_t writes = w->store.writes();
  w->connect();
  CHECK(w->syncWithin(3000));
  CHECK(w->phone.stats().snapshots == 1);
  CHECK(w->phone.stats().confirms == 1);
  CHECK(w->store.writes() == writes);  // nothing rewritten
  CHECK(w->robot->indicator() == SyncIndicator::Synced);
}

TEST_CASE("integration", presence_signal_loss_restart_and_return_into_range) {
  auto w = makeWorld();
  w->phone.loadSample(w->now);
  w->connect();
  CHECK(w->robot->presence().phase() == PresencePhase::Connecting);  // before the first exchange
  REQUIRE(w->syncWithin(3000));
  CHECK(w->robot->presence().phase() == PresencePhase::Connected);
  // Paired during this session (the passkey pairing succeeded).
  w->robot->onPairingComplete(true, w->now);
  // Signal lost mid-session: "Verbindung verloren", then waiting.
  w->phone.disconnect(w->now);
  w->run(100);
  CHECK(w->robot->presence().phase() == PresencePhase::Lost);
  w->run(proto::kLostShowMs + 100);
  CHECK(w->robot->presence().phase() == PresencePhase::Reconnecting);
  // Back in range: reconnects and syncs automatically (changes made while
  // away arrive), no duplicate tasks.
  w->phone.addTask("Unterwegs angelegt", TaskPriority::Normal, 0, w->now);
  w->connect();
  REQUIRE(w->syncWithin(3000));
  CHECK(w->robotMatchesPhone());
  CHECK(w->robot->presence().connects() == 2);
  // Robot restart: the list comes from flash; with a stored bond the robot
  // waits for its phone, which reconnects and confirms without a resend.
  w->restartRobot();
  REQUIRE(w->robotLoadOk);
  w->robot->presence().setKnownPhone(true);
  w->run(50);
  CHECK(w->robot->presence().phase() == PresencePhase::Reconnecting);
  CHECK(w->robotMatchesPhone());
  w->connect();
  REQUIRE(w->syncWithin(3000));
  CHECK(w->robotMatchesPhone());
  CHECK(w->robot->presence().phase() == PresencePhase::Connected);
}

TEST_CASE("integration", sync_large_list_at_minimum_and_large_mtu) {
  for (uint16_t mtu : {uint16_t(23), uint16_t(247)}) {
    auto w = makeWorld();
    w->phone.loadMany(proto::kMaxTasks, w->now);
    w->connect(mtu);
    CHECK_MSG(w->syncWithin(20000), "mtu %u state %s err %s", mtu, phoneSyncStateName(w->phone.syncState()),
              w->phone.lastError());
    CHECK(w->robot->state().count == proto::kMaxTasks);
    CHECK(w->robotMatchesPhone());
  }
}

TEST_CASE("integration", sync_robot_toggle_reaches_phone) {
  auto w = makeWorld();
  w->phone.loadSample(w->now);
  w->connect();
  REQUIRE(w->syncWithin(3000));
  const TodoTask& t = w->robot->state().tasks[0];
  std::string id = t.id;
  const bool before = t.completed;
  CHECK(w->robot->toggleCompleted(id.c_str(), w->now));
  CHECK(w->robot->state().pendingCount == 1);
  w->run(1500);
  CHECK(w->phone.find(id.c_str())->completed == !before);
  CHECK(w->robot->state().pendingCount == 0);
  CHECK(w->phone.stats().appliedRobotChanges == 1);
  CHECK(w->syncWithin(3000));
  CHECK(w->robotMatchesPhone());
}

TEST_CASE("integration", sync_offline_robot_toggle_survives_restart) {
  auto w = makeWorld();
  w->phone.loadSample(w->now);
  w->connect();
  REQUIRE(w->syncWithin(3000));
  w->phone.disconnect(w->now);
  std::string id = w->robot->state().tasks[2].id;
  const bool before = w->robot->state().tasks[2].completed;
  w->robot->toggleCompleted(id.c_str(), w->now);
  w->run(1000);  // debounced save
  w->restartRobot();
  CHECK(w->robotLoadOk);
  CHECK(w->robot->state().pendingCount == 1);
  CHECK(w->robot->state().tasks[w->robot->state().find(id.c_str())].completed == !before);
  w->connect();
  CHECK(w->syncWithin(3000));
  CHECK(w->phone.find(id.c_str())->completed == !before);
  CHECK(w->robotMatchesPhone());
  CHECK(w->phone.stats().snapshots == 1);  // the robot kept its revision: delta, not snapshot
}

TEST_CASE("integration", sync_conflict_phone_edit_wins) {
  auto w = makeWorld();
  w->phone.loadSample(w->now);
  w->connect();
  REQUIRE(w->syncWithin(3000));
  w->phone.disconnect(w->now);
  std::string id = w->robot->state().tasks[0].id;
  const bool before = w->robot->state().tasks[0].completed;
  w->robot->toggleCompleted(id.c_str(), w->now);  // offline on the robot
  w->run(100);
  w->phone.editTitle(id.c_str(), "Edited on the phone", w->now);  // newer edit on the phone
  w->run(100);
  w->connect();
  CHECK(w->syncWithin(3000));
  CHECK(w->phone.stats().rejectedRobotChanges == 1);
  const TodoTask& t = w->robot->state().tasks[w->robot->state().find(id.c_str())];
  CHECK(std::strcmp(t.title, "Edited on the phone") == 0);
  CHECK(t.completed == before);  // robot value replaced by the phone's truth
  CHECK(w->robot->state().pendingCount == 0);
  CHECK(w->robotMatchesPhone());
}

TEST_CASE("integration", sync_repeated_robot_toggles_during_sync) {
  auto w = makeWorld();
  w->phone.loadSample(w->now);
  w->connect();
  REQUIRE(w->syncWithin(3000));
  std::string id = w->robot->state().tasks[1].id;
  const bool before = w->robot->state().tasks[1].completed;
  w->robot->toggleCompleted(id.c_str(), w->now);
  w->run(60);  // phone fetched and applied the change; delta not yet confirmed
  w->robot->toggleCompleted(id.c_str(), w->now);
  w->run(60);
  w->robot->toggleCompleted(id.c_str(), w->now);
  CHECK(w->syncWithin(5000));
  w->run(2000);
  CHECK(w->phone.find(id.c_str())->completed == !before);
  CHECK(w->robot->state().tasks[w->robot->state().find(id.c_str())].completed == !before);
  CHECK(w->robot->state().pendingCount == 0);
  CHECK(w->robotMatchesPhone());
}

TEST_CASE("integration", sync_interrupted_transfer_keeps_last_good_snapshot) {
  auto w = makeWorld();
  w->phone.loadSample(w->now);
  w->connect(23);
  REQUIRE(w->syncWithin(3000));
  const int before = w->robot->state().count;
  const uint32_t rev = w->robot->state().revision;
  w->phone.loadMany(80, w->now);  // big change
  w->link->cutAfter(60);          // connection drops in the middle of the transfer
  w->run(3000);
  CHECK(!w->phone.connected());
  CHECK(w->robot->state().count == before);  // untouched
  CHECK(w->robot->state().revision == rev);
  CHECK(w->robot->indicator() == SyncIndicator::Offline);
  w->connect(23);
  CHECK(w->syncWithin(20000));
  CHECK(w->robotMatchesPhone());
}

TEST_CASE("integration", sync_recovers_from_lost_and_corrupted_frames) {
  auto w = makeWorld();
  w->phone.loadMany(30, w->now);
  w->connect(23);
  w->run(40);
  w->link->dropFrames(2);
  w->run(200);
  w->link->corruptNextFrame();
  CHECK(w->syncWithin(30000));
  CHECK(w->robotMatchesPhone());
  CHECK(w->robot->stats().nacks + w->phone.stats().retries > 0);
}

TEST_CASE("integration", sync_storage_failure_never_acks) {
  auto w = makeWorld();
  w->phone.loadSample(w->now);
  w->store.failNextWrite();
  w->connect();
  w->run(800);
  CHECK(!w->phone.inSync());
  CHECK(!w->robot->state().hasSnapshot);  // nothing half-applied
  CHECK(w->robot->stats().saveFailures == 1);
  CHECK(w->syncWithin(10000));  // retried later
  CHECK(w->robotMatchesPhone());
}

// The ESP32 writes the list on a background task: the ACK must wait for the
// write, the old list stays visible meanwhile, and a failed write is retried.
TEST_CASE("integration", sync_async_save_acks_only_after_write) {
  auto w = makeWorld();
  w->store.setWriteLatency(30);  // 30 update() calls = 300 ms
  w->phone.loadSample(w->now);
  w->connect();
  bool sawSaving = false, ackedWhileSaving = false;
  for (int i = 0; i < 300 && !w->phone.inSync(); ++i) {
    w->step();
    if (w->store.writeRunning()) {
      sawSaving = true;
      CHECK(w->robot->saveInProgress());
      CHECK(w->robot->indicator() == SyncIndicator::Syncing);
      CHECK(!w->robot->state().hasSnapshot);  // still the old (empty) list
      ackedWhileSaving |= w->phone.inSync();
    }
  }
  CHECK(sawSaving);
  CHECK(!ackedWhileSaving);
  CHECK(w->phone.inSync());
  CHECK(w->robotMatchesPhone());

  // A tap on the robot while the next list is stored is refused, not lost later.
  w->phone.addTask("Neue Aufgabe", TaskPriority::Normal, 0, w->now);
  bool refused = false;
  for (int i = 0; i < 300 && !w->phone.inSync(); ++i) {
    w->step();
    if (w->robot->saveInProgress() && w->robot->state().count > 0)
      refused |= !w->robot->toggleCompleted(w->robot->state().tasks[0].id, w->now);
  }
  CHECK(refused);
  CHECK(w->phone.inSync());
  CHECK(w->robotMatchesPhone());

  // Failure during an asynchronous write: no ACK, old list kept, retried.
  w->phone.addTask("Noch eine", TaskPriority::High, 0, w->now);
  w->store.failNextWrite();
  for (int i = 0; i < 1000 && w->robot->stats().saveFailures == 0; ++i) w->step();
  CHECK(w->robot->stats().saveFailures >= 1);
  CHECK(!w->phone.inSync());
  CHECK(w->syncWithin(15000));
  CHECK(w->robotMatchesPhone());
}

TEST_CASE("integration", sync_corrupt_storage_recovers_with_snapshot) {
  auto w = makeWorld();
  w->phone.loadSample(w->now);
  w->connect();
  REQUIRE(w->syncWithin(3000));
  w->phone.disconnect(w->now);
  w->store.corrupt(40);
  w->restartRobot();
  CHECK(!w->robotLoadOk);
  CHECK(w->robot->state().count == 0);
  w->connect();
  CHECK(w->syncWithin(3000));
  CHECK(w->robotMatchesPhone());
  CHECK(w->phone.stats().snapshots == 2);
}

TEST_CASE("integration", sync_phone_reinstall_replaces_robot_list) {
  auto w = makeWorld();
  w->phone.loadSample(w->now);
  w->connect();
  REQUIRE(w->syncWithin(3000));
  w->phone.reinstall(w->now);
  w->phone.addTask("Only task", TaskPriority::Normal, 0, w->now);
  CHECK(w->syncWithin(3000));
  CHECK(w->robot->state().count == 1);
  CHECK(w->robotMatchesPhone());
}

TEST_CASE("integration", sync_empty_list) {
  auto w = makeWorld();
  w->phone.loadSample(w->now);
  w->connect();
  REQUIRE(w->syncWithin(3000));
  w->phone.deleteAll(w->now);
  CHECK(w->syncWithin(3000));
  CHECK(w->robot->state().count == 0);
  CHECK(w->robot->state().hasSnapshot);
}

TEST_CASE("integration", robot_rejects_invalid_messages_without_damage) {
  static MemoryFileStore store;
  auto mem = std::make_unique<RobotLinkMemory>();
  RobotLink robot(*mem, store);
  RawTx tx;
  robot.setTransport(&tx);
  robot.begin(0, 7);
  robot.onConnect(23, 0);
  robot.onSubscribe(true, 0);

  sendRaw(robot, LinkChannel::Command, R"({"type":"hello","v":2,"time":1})", 1, 0);
  CHECK(replyIs(tx.last, "nack", "VERSION"));
  sendRaw(robot, LinkChannel::Command, "{not json", 2, 0);
  CHECK(replyIs(tx.last, "nack", "PARSE"));
  sendRaw(robot, LinkChannel::Command, R"({"type":"selfDestruct"})", 3, 0);
  CHECK(replyIs(tx.last, "nack", "UNKNOWN_TYPE"));

  sendRaw(robot, LinkChannel::Data, snapshotJson(3), 4, 0);
  CHECK_MSG(replyIs(tx.last, "ack"), "%s", tx.last.c_str());
  CHECK(robot.state().count == 3);
  const uint32_t saves = robot.stats().saves;

  // same message again (lost ack) -> acknowledged, not re-applied
  sendRaw(robot, LinkChannel::Data, snapshotJson(3), 4, 0);
  CHECK(replyIs(tx.last, "ack"));
  CHECK(robot.stats().duplicates == 1);
  CHECK(robot.stats().saves == saves);

  // too many tasks -> rejected, old list kept
  sendRaw(robot, LinkChannel::Data, snapshotJson(proto::kMaxTasks + 1, 6), 5, 0);
  CHECK(replyIs(tx.last, "nack", "TOO_MANY_TASKS") || replyIs(tx.last, "nack", "TOO_LARGE"));
  CHECK(robot.state().count == 3);

  // invalid task id / priority
  std::string bad = R"({"type":"snapshot","syncId":"aaaaaaaa-0000-4000-8000-000000000001","revision":9,"tasks":[)" +
                    std::string(R"({"id":"../../etc","title":"x","completed":false,"priority":"normal","updatedAt":1})") +
                    "]}";
  sendRaw(robot, LinkChannel::Data, bad, 6, 0);
  CHECK(replyIs(tx.last, "nack", "PARSE"));
  bad = R"({"type":"snapshot","syncId":"aaaaaaaa-0000-4000-8000-000000000001","revision":9,"tasks":[)" +
        taskJson(1).replace(taskJson(1).find("normal"), 6, "urgent") + "]}";
  sendRaw(robot, LinkChannel::Data, bad, 7, 0);
  CHECK(replyIs(tx.last, "nack", "PARSE"));

  // delta against the wrong base
  sendRaw(robot, LinkChannel::Data,
          R"({"type":"delta","syncId":"aaaaaaaa-0000-4000-8000-000000000001","baseRevision":2,"revision":8,"upserts":[],"deletes":[]})",
          8, 0);
  CHECK(replyIs(tx.last, "nack", "BASE_MISMATCH"));
  // delta for another phone database
  sendRaw(robot, LinkChannel::Data,
          R"({"type":"delta","syncId":"bbbbbbbb-0000-4000-8000-000000000001","baseRevision":5,"revision":8,"upserts":[],"deletes":[]})",
          9, 0);
  CHECK(replyIs(tx.last, "nack", "BASE_MISMATCH"));
  CHECK(robot.state().count == 3);
  CHECK(robot.state().revision == 5);

  // titles longer than the limit are cut on a UTF-8 boundary
  std::string longTitle(200, 'a');
  longTitle[118] = '\xC3';
  longTitle[119] = '\xA4';
  longTitle[120] = '\xC3';
  longTitle[121] = '\xB6';
  std::string t = R"({"type":"snapshot","syncId":"aaaaaaaa-0000-4000-8000-000000000001","revision":10,"tasks":[)"
                  R"({"id":"00000000-0000-4000-8000-000000000001","title":")" +
                  longTitle + R"(","completed":true,"priority":"high","dueDate":5,"updatedAt":1,"deletedAt":null}]})";
  sendRaw(robot, LinkChannel::Data, t, 10, 0);
  CHECK(replyIs(tx.last, "ack"));
  REQUIRE(robot.state().count == 1);
  CHECK(std::strlen(robot.state().tasks[0].title) == 120);

  // an incomplete message times out with a nack
  std::string part = snapshotJson(2, 11);
  proto::FrameEncoder enc;
  enc.begin(reinterpret_cast<const uint8_t*>(part.data()), part.size(), 11, 20);
  uint8_t f[32];
  size_t n = enc.next(f);
  robot.onWrite(LinkChannel::Data, f, n, 100);
  robot.update(100 + proto::kReassemblyTimeoutMs + 1);
  CHECK(replyIs(tx.last, "nack", "TIMEOUT"));
  CHECK(robot.state().revision == 10);
}

TEST_CASE("integration", robot_handles_disconnect_mid_message) {
  static MemoryFileStore store;
  auto mem = std::make_unique<RobotLinkMemory>();
  RobotLink robot(*mem, store);
  RawTx tx;
  robot.setTransport(&tx);
  robot.begin(0, 9);
  robot.onConnect(23, 0);
  robot.onSubscribe(true, 0);
  std::string snap = snapshotJson(5);
  proto::FrameEncoder enc;
  enc.begin(reinterpret_cast<const uint8_t*>(snap.data()), snap.size(), 1, 20);
  uint8_t f[32];
  for (int i = 0; i < 10; ++i) {
    size_t n = enc.next(f);
    robot.onWrite(LinkChannel::Data, f, n, 0);
  }
  CHECK(robot.indicator() == SyncIndicator::Syncing);
  robot.onDisconnect(10);
  CHECK(robot.indicator() == SyncIndicator::Offline);
  CHECK(robot.state().count == 0);
  // writes while disconnected are ignored
  size_t n = enc.next(f);
  robot.onWrite(LinkChannel::Data, f, n, 20);
  CHECK(robot.stats().framesIn == 10);
}
