#include "SimBle.h"

#include <cstdio>
#include <cstring>

#include "../../common/Types.h"
#include "../../protocol/Json.h"

namespace re {

using proto::JsonArrayIter;
using proto::JsonType;
using proto::JsonView;
using proto::JsonWriter;

namespace {
constexpr uint32_t kReplyTimeoutMs = 5000;
constexpr int kMaxAttempts = 3;
constexpr uint32_t kErrorRetryMs = 3000;
constexpr int32_t kTzOffsetMin = 60;  // CET in the simulation
}  // namespace

// ------------------------------------------------------------ frame queue --
bool SimFrameQueue::push(uint8_t ch, const uint8_t* d, size_t n) {
  if (count_ >= kCap || n > proto::kMaxFrameSize) return false;
  SimFrame& f = q_[tail_];
  f.ch = ch;
  f.len = static_cast<uint16_t>(n);
  std::memcpy(f.data, d, n);
  tail_ = (tail_ + 1) % kCap;
  ++count_;
  return true;
}

bool SimFrameQueue::pop(SimFrame& out) {
  if (count_ == 0) return false;
  out = q_[head_];
  head_ = (head_ + 1) % kCap;
  --count_;
  return true;
}

// --------------------------------------------------------------- the link --
bool SimBleLink::notifyAck(const uint8_t* frame, size_t len) {
  if (!connected_) return true;  // nobody listening: drop
  return toPhone_.push(2, frame, len);
}

void SimBleLink::setStatus(const uint8_t* value, size_t len, bool notify) {
  std::memcpy(status_, value, len < sizeof(status_) ? len : sizeof(status_));
  if (notify) ++statusNotifies_;
}

void SimBleLink::setInfo(const char* json, size_t len) {
  if (len >= sizeof(info_)) len = sizeof(info_) - 1;
  std::memcpy(info_, json, len);
  info_[len] = '\0';
}

void SimBleLink::connect(uint16_t mtu, uint32_t nowMs) {
  toRobot_.clear();
  toPhone_.clear();
  connected_ = true;
  robot_.onConnect(mtu, nowMs);
}

void SimBleLink::disconnect(uint32_t nowMs) {
  if (!connected_) return;
  connected_ = false;
  toRobot_.clear();
  toPhone_.clear();
  cutAfter_ = -1;
  robot_.onDisconnect(nowMs);
}

bool SimBleLink::write(uint8_t ch, const uint8_t* frame, size_t len) {
  if (!connected_) return false;
  return toRobot_.push(ch, frame, len);
}

void SimBleLink::pump(uint32_t nowMs, int maxFrames) {
  SimFrame f;
  // Like the ESP32 transport: nothing new while a list is being stored.
  for (int i = 0; i < maxFrames && connected_ && !robot_.saveInProgress() && toRobot_.pop(f); ++i) {
    if (dropNext_ > 0) {
      --dropNext_;
      continue;
    }
    if (corruptNext_ && f.len > proto::kFirstHeaderSize) {
      corruptNext_ = false;
      f.data[f.len - 1] ^= 0xFF;
    }
    robot_.onWrite(f.ch == 0 ? LinkChannel::Command : LinkChannel::Data, f.data, f.len, nowMs);
    if (cutAfter_ > 0 && --cutAfter_ == 0) {
      disconnect(nowMs);
      return;
    }
  }
}

// ------------------------------------------------------------- the phone --
const char* phoneSyncStateName(PhoneSyncState s) {
  switch (s) {
    case PhoneSyncState::Disconnected: return "disconnected";
    case PhoneSyncState::AwaitHello: return "hello";
    case PhoneSyncState::AwaitChanges: return "changes";
    case PhoneSyncState::AwaitChangesAck: return "changes-ack";
    case PhoneSyncState::AwaitDataAck: return "data-ack";
    case PhoneSyncState::AwaitArtAck: return "art-ack";
    case PhoneSyncState::Idle: return "idle";
    case PhoneSyncState::Error: return "error";
  }
  return "?";
}

SimPhone::SimPhone(uint32_t seed) : rng_(seed ? seed : 0x1234567u), asm_(rx_, sizeof(rx_)) {
  newId(syncId_);
  newId(clientId_);
}

void SimPhone::newId(char* out) {
  static const char hex[] = "0123456789abcdef";
  for (int i = 0, k = 0; i < proto::kIdLength; ++i) {
    if (i == 8 || i == 13 || i == 18 || i == 23) {
      out[i] = '-';
      continue;
    }
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    int v = static_cast<int>((rng_ >> 9) & 15);
    if (k == 12) v = 4;                 // version 4
    if (k == 16) v = 8 | (v & 3);       // variant
    out[i] = hex[v];
    ++k;
  }
  out[proto::kIdLength] = '\0';
}

void SimPhone::markDirty(uint32_t nowMs) {
  dirty_ = true;
  dirtySinceMs_ = nowMs;
}

void SimPhone::compactTombstones() {
  // Simulation shortcut for the 30-day rule: drop tombstones the robot has
  // already confirmed (single robot).
  int w = 0;
  for (int i = 0; i < count_; ++i) {
    if (tasks_[i].deletedAt != 0 && hasAcked_ && tasks_[i].rev <= ackedRevision_) continue;
    tasks_[w++] = tasks_[i];
  }
  count_ = w;
}

int SimPhone::addTask(const char* title, TaskPriority p, int64_t due, uint32_t nowMs) {
  if (count_ >= kMaxTasks) compactTombstones();
  if (count_ >= kMaxTasks) return -1;
  PhoneTask& t = tasks_[count_];
  t = PhoneTask{};
  newId(t.id);
  std::snprintf(t.title, sizeof(t.title), "%s", title);
  t.priority = p;
  t.dueDate = due;
  t.createdAt = t.updatedAt = t.editedAt = unixNow(nowMs);
  t.rev = bump();
  markDirty(nowMs);
  return count_++;
}

static PhoneTask* findMutable(PhoneTask* tasks, int count, const char* id) {
  for (int i = 0; i < count; ++i)
    if (std::strcmp(tasks[i].id, id) == 0) return &tasks[i];
  return nullptr;
}

const PhoneTask* SimPhone::find(const char* id) const {
  for (int i = 0; i < count_; ++i)
    if (std::strcmp(tasks_[i].id, id) == 0) return &tasks_[i];
  return nullptr;
}

bool SimPhone::setCompleted(const char* id, bool completed, uint32_t nowMs) {
  PhoneTask* t = findMutable(tasks_, count_, id);
  if (!t || t->deletedAt) return false;
  t->completed = completed;
  int64_t now = unixNow(nowMs);
  t->updatedAt = now > t->updatedAt ? now : t->updatedAt + 1;
  t->editedAt = t->updatedAt;
  t->rev = bump();
  markDirty(nowMs);
  return true;
}

bool SimPhone::editTitle(const char* id, const char* title, uint32_t nowMs) {
  PhoneTask* t = findMutable(tasks_, count_, id);
  if (!t || t->deletedAt) return false;
  std::snprintf(t->title, sizeof(t->title), "%s", title);
  int64_t now = unixNow(nowMs);
  t->updatedAt = now > t->updatedAt ? now : t->updatedAt + 1;
  t->editedAt = t->updatedAt;
  t->rev = bump();
  markDirty(nowMs);
  return true;
}

bool SimPhone::deleteTask(const char* id, uint32_t nowMs) {
  PhoneTask* t = findMutable(tasks_, count_, id);
  if (!t || t->deletedAt) return false;
  int64_t now = unixNow(nowMs);
  t->deletedAt = now;
  t->updatedAt = now > t->updatedAt ? now : t->updatedAt + 1;
  t->editedAt = t->updatedAt;
  t->rev = bump();
  markDirty(nowMs);
  return true;
}

void SimPhone::deleteAll(uint32_t nowMs) {
  for (int i = 0; i < count_; ++i)
    if (!tasks_[i].deletedAt) deleteTask(tasks_[i].id, nowMs);
}

void SimPhone::loadSample(uint32_t nowMs) {
  deleteAll(nowMs);
  const int64_t day = 24LL * 3600 * 1000;
  const int64_t now = unixNow(nowMs);
  addTask("Einkaufen gehen", TaskPriority::High, now + 3 * 3600 * 1000, nowMs);
  addTask("Robotergehäuse fertig drucken", TaskPriority::High, 0, nowMs);
  addTask("Zahnarzt anrufen", TaskPriority::Normal, now + day, nowMs);
  addTask("Pflanzen gießen", TaskPriority::Normal, 0, nowMs);
  addTask("Mit Tom im Café treffen", TaskPriority::Normal, now + 2 * day, nowMs);
  addTask("Zugtickets buchen", TaskPriority::Low, now + 6 * day, nowMs);
  addTask("Fotos vom Sommerurlaub in den Bergen sortieren", TaskPriority::Low, 0, nowMs);
  int k = addTask("Stromrechnung bezahlen", TaskPriority::Normal, 0, nowMs);
  if (k >= 0) setCompleted(tasks_[k].id, true, nowMs);
  k = addTask("E-Mails beantworten", TaskPriority::Normal, 0, nowMs);
  if (k >= 0) setCompleted(tasks_[k].id, true, nowMs);
}

void SimPhone::loadMany(int n, uint32_t nowMs) {
  deleteAll(nowMs);
  compactTombstones();
  static const char* const kWords[] = {"Prüfen", "Bestellen", "Putzen", "Planen", "Reparieren", "Schreiben", "Lesen", "Vorbereiten"};
  static const char* const kThings[] = {"Garage", "Rechnungen", "Fahrrad", "Newsletter", "Drucker", "Notizen", "Folien", "Garten"};
  for (int i = 0; i < n; ++i) {
    char title[64];
    std::snprintf(title, sizeof(title), "%s: %s #%d", kThings[(i / 8) % 8], kWords[i % 8], i + 1);
    int k = addTask(title, static_cast<TaskPriority>(i % 3), 0, nowMs);
    if (k >= 0 && i % 5 == 4) setCompleted(tasks_[k].id, true, nowMs);
  }
}

int SimPhone::liveCount() const {
  int n = 0;
  for (int i = 0; i < count_; ++i) n += tasks_[i].deletedAt ? 0 : 1;
  return n;
}

const PhoneTask* SimPhone::pick(uint32_t r) const {
  int live = liveCount();
  if (live == 0) return nullptr;
  int want = static_cast<int>(r % static_cast<uint32_t>(live));
  for (int i = 0; i < count_; ++i) {
    if (tasks_[i].deletedAt) continue;
    if (want-- == 0) return &tasks_[i];
  }
  return nullptr;
}

void SimPhone::reinstall(uint32_t nowMs) {
  count_ = 0;
  revision_ = 0;
  newId(syncId_);
  hasAcked_ = false;
  ackedRevision_ = 0;
  robotStoreId_[0] = '\0';
  markDirty(nowMs);
}

// ---------------------------------------------------------------- link --
void SimPhone::connect(SimBleLink& link, uint16_t mtu, uint32_t nowMs) {
  link_ = &link;
  mtu_ = mtu;
  link.connect(mtu, nowMs);
  // Verify the robot's identity (INFO) before any task data is sent.
  JsonView info = proto::jsonParse(link.info(), std::strlen(link.info()));
  JsonView p;
  int64_t v = 0;
  if (!info.valid() || !info.get("p", p) || !p.equals(proto::kProtocolName) || !info.getInt64("v", v) ||
      v != proto::kProtocolVersion) {
    fail("not a robot", nowMs);
    link.disconnect(nowMs);
    link_ = nullptr;
    state_ = PhoneSyncState::Disconnected;
    return;
  }
  link.subscribe(nowMs);
  asm_.reset();
  sending_ = false;
  startSync(nowMs);
}

void SimPhone::disconnect(uint32_t nowMs) {
  if (link_) link_->disconnect(nowMs);
  link_ = nullptr;
  state_ = PhoneSyncState::Disconnected;
  sending_ = false;
  asm_.reset();
}

void SimPhone::fail(const char* why, uint32_t nowMs) {
  lastError_ = why;
  state_ = PhoneSyncState::Error;
  errorSinceMs_ = nowMs;
  sending_ = false;
  lastSyncOk_ = false;
}

void SimPhone::sendMessage(uint8_t ch, size_t len, uint32_t nowMs) {
  if (++tx_ == 0) tx_ = 1;
  msgLen_ = len;
  encCh_ = ch;
  attempts_ = 1;
  enc_.begin(reinterpret_cast<const uint8_t*>(msg_), len, tx_, mtu_ > 3 ? mtu_ - 3u : 20u);
  sending_ = true;
  awaitSinceMs_ = nowMs;
  asm_.reset();
}

bool SimPhone::sendCommand(const char* json, size_t len, uint32_t nowMs) {
  if (json != msg_) std::memmove(msg_, json, len);
  sendMessage(0, len, nowMs);
  return true;
}

bool SimPhone::sendData(const char* json, size_t len, uint32_t nowMs) {
  if (json != msg_) std::memmove(msg_, json, len);
  sendMessage(1, len, nowMs);
  return true;
}

void SimPhone::startSync(uint32_t nowMs) {
  JsonWriter w(msg_, sizeof(msg_));
  w.beginObject()
      .kv("type", "hello")
      .kv("v", static_cast<int64_t>(proto::kProtocolVersion))
      .kv("time", unixNow(nowMs))
      .kv("tzOffsetMin", static_cast<int64_t>(kTzOffsetMin))
      .kv("clientId", clientId_);
  if (coverMode_ != SimCoverMode::Off) w.key("caps").beginArray().str("artwork").endArray();
  w.endObject();
  dirty_ = false;
  changesWanted_ = false;
  state_ = PhoneSyncState::AwaitHello;
  sendCommand(msg_, w.length(), nowMs);
}

size_t SimPhone::writeTask(JsonWriter& w, const PhoneTask& t) const {
  w.beginObject().kv("id", t.id).kv("title", t.title).kvb("completed", t.completed).kv("priority",
                                                                                        priorityName(t.priority));
  w.key("dueDate");
  if (t.dueDate) w.num(t.dueDate);
  else w.null();
  w.kv("updatedAt", t.updatedAt).kv("editedAt", t.editedAt);
  w.key("deletedAt");
  if (t.deletedAt) w.num(t.deletedAt);
  else w.null();
  w.endObject();
  return w.length();
}

void SimPhone::sendDataUpdate(uint32_t nowMs, bool forceSnapshot) {
  // More tasks than the robot holds: always a snapshot of the most relevant ones.
  const bool overLimit = liveCount() > proto::kMaxTasks;
  const bool canDelta = !forceSnapshot && !overLimit && hasAcked_ && std::strcmp(robotSyncId_, syncId_) == 0 &&
                        robotRevision_ == ackedRevision_;
  JsonWriter w(msg_, sizeof(msg_));
  if (canDelta) {
    w.beginObject()
        .kv("type", "delta")
        .kv("syncId", syncId_)
        .kv("baseRevision", static_cast<int64_t>(ackedRevision_))
        .kv("revision", static_cast<int64_t>(revision_))
        .key("upserts")
        .beginArray();
    int changed = 0;
    for (int i = 0; i < count_; ++i) {
      const PhoneTask& t = tasks_[i];
      if (t.rev <= ackedRevision_ || t.deletedAt) continue;
      writeTask(w, t);
      ++changed;
    }
    w.endArray().key("deletes").beginArray();
    for (int i = 0; i < count_; ++i) {
      const PhoneTask& t = tasks_[i];
      if (t.rev <= ackedRevision_ || !t.deletedAt) continue;
      w.str(t.id);
      ++changed;
    }
    w.endArray().endObject();
    if (changed == 0) ++stats_.confirms;
    else ++stats_.deltas;
    pendingSnapshot_ = false;
  } else {
    w.beginObject()
        .kv("type", "snapshot")
        .kv("syncId", syncId_)
        .kv("revision", static_cast<int64_t>(revision_))
        .key("tasks")
        .beginArray();
    int sent = 0;
    for (int pass = 0; pass < 2; ++pass)  // active tasks first
      for (int i = 0; i < count_ && sent < proto::kMaxTasks; ++i) {
        const PhoneTask& t = tasks_[i];
        if (t.deletedAt || t.completed != (pass == 1)) continue;
        writeTask(w, t);
        ++sent;
      }
    w.endArray().endObject();
    ++stats_.snapshots;
    pendingSnapshot_ = true;
  }
  if (!w.ok()) {
    fail("message too large", nowMs);
    return;
  }
  pendingSentRevision_ = revision_;
  dirty_ = false;
  state_ = PhoneSyncState::AwaitDataAck;
  sendData(msg_, w.length(), nowMs);
}

void SimPhone::applyChanges(const JsonView& root, uint32_t nowMs) {
  JsonView list;
  if (!root.get("changes", list) || list.type() != JsonType::Array) {
    fail("bad changes", nowMs);
    return;
  }
  // Results go into a small side buffer; the outgoing message is built after.
  static char results[4096];
  JsonWriter r(results, sizeof(results));
  r.beginArray();
  int64_t upTo = 0;
  int n = 0;
  JsonArrayIter it(list);
  JsonView c;
  while (it.next(c)) {
    int64_t seq = 0, changedAt = 0, base = 0;
    bool completed = false;
    char id[proto::kIdLength + 1];
    if (!c.getInt64("seq", seq) || !c.getString("id", id, sizeof(id)) || !c.getBool("completed", completed) ||
        !c.getInt64("changedAt", changedAt) || !c.getInt64("baseEditedAt", base))
      continue;
    if (seq > upTo) upTo = seq;
    ++n;
    PhoneTask* t = findMutable(tasks_, count_, id);
    bool applied = false;
    if (t && !t->deletedAt && t->editedAt == base) {
      applied = true;
      int64_t now = unixNow(nowMs);
      int64_t u = now;
      if (changedAt > u) u = changedAt;
      if (t->updatedAt + 1 > u) u = t->updatedAt + 1;
      t->completed = completed;
      t->updatedAt = u;
      t->rev = bump();
      ++stats_.appliedRobotChanges;
    } else {
      // Rejected: the iPhone's version wins and is sent again so the robot
      // drops its local value.
      if (t) t->rev = bump();
      ++stats_.rejectedRobotChanges;
    }
    r.beginObject().kv("seq", seq).kvb("applied", applied).endObject();
  }
  r.endArray();
  if (n == 0) {
    sendDataUpdate(nowMs, false);
    return;
  }
  JsonWriter w(msg_, sizeof(msg_));
  w.beginObject().kv("type", "changesAck").kv("upTo", upTo).key("results").rawJson(results, r.length()).endObject();
  if (!r.ok() || !w.ok()) {
    fail("changesAck too large", nowMs);
    return;
  }
  state_ = PhoneSyncState::AwaitChangesAck;
  sendCommand(msg_, w.length(), nowMs);
}

void SimPhone::onMessage(const char* json, size_t len, uint32_t nowMs) {
  JsonView root = proto::jsonParse(json, len);
  JsonView type;
  if (!root.valid() || !root.get("type", type)) return;

  if (type.equals("nowPlaying")) {
    char key[12] = {};
    bool need = false;
    root.getString("key", key, sizeof(key));
    root.getBool("needArt", need);
    uint32_t k = 0;
    npKey_ = parseArtworkKey(key, std::strlen(key), k) ? k : 0;
    coverWanted_ = need && coverMode_ != SimCoverMode::Off ? npKey_ : 0;
    return;
  }
  if (type.equals("changesAvailable")) {
    if (state_ == PhoneSyncState::Idle) {
      JsonWriter w(msg_, sizeof(msg_));
      w.beginObject().kv("type", "getChanges").endObject();
      state_ = PhoneSyncState::AwaitChanges;
      sendCommand(msg_, w.length(), nowMs);
    } else {
      changesWanted_ = true;
    }
    return;
  }
  int64_t tx = -1;
  if (!root.getInt64("tx", tx) || tx != tx_) return;  // reply to an older message
  sending_ = false;

  if (type.equals("nack")) {
    ++stats_.nacks;
    char code[24] = {};
    root.getString("code", code, sizeof(code));
    int64_t resume = -1;
    if (std::strcmp(code, "SEQ") == 0 && root.getInt64("resume", resume) && resume >= 0) {
      enc_.seek(static_cast<uint16_t>(resume));
      sending_ = true;
      awaitSinceMs_ = nowMs;
      return;
    }
    if (std::strcmp(code, "BASE_MISMATCH") == 0) {
      sendDataUpdate(nowMs, true);
      return;
    }
    if ((std::strcmp(code, "CRC") == 0 || std::strcmp(code, "TIMEOUT") == 0 || std::strcmp(code, "LENGTH") == 0 ||
         std::strcmp(code, "BUSY") == 0) &&
        attempts_ < kMaxAttempts) {
      ++attempts_;
      ++stats_.retries;
      enc_.begin(reinterpret_cast<const uint8_t*>(msg_), msgLen_, tx_, mtu_ > 3 ? mtu_ - 3u : 20u);
      sending_ = true;
      awaitSinceMs_ = nowMs;
      return;
    }
    static char err[40];
    std::snprintf(err, sizeof(err), "robot: %s", code);
    fail(err, nowMs);
    return;
  }

  switch (state_) {
    case PhoneSyncState::AwaitHello: {
      if (!type.equals("hello")) break;
      char storeId[17] = {};
      int64_t rev = 0, pending = 0;
      root.getString("storeId", storeId, sizeof(storeId));
      root.getString("syncId", robotSyncId_, sizeof(robotSyncId_));
      root.getInt64("revision", rev);
      root.getInt64("pending", pending);
      if (std::strcmp(storeId, robotStoreId_) != 0) {
        std::memcpy(robotStoreId_, storeId, sizeof(robotStoreId_));
        hasAcked_ = false;  // another robot or a wiped one
        ackedRevision_ = 0;
      }
      robotRevision_ = static_cast<uint32_t>(rev);
      robotPending_ = static_cast<int>(pending);
      if (pending > 0) {
        JsonWriter w(msg_, sizeof(msg_));
        w.beginObject().kv("type", "getChanges").endObject();
        state_ = PhoneSyncState::AwaitChanges;
        sendCommand(msg_, w.length(), nowMs);
      } else {
        sendDataUpdate(nowMs, false);
      }
      return;
    }
    case PhoneSyncState::AwaitChanges:
      if (type.equals("changes")) {
        applyChanges(root, nowMs);
        return;
      }
      break;
    case PhoneSyncState::AwaitChangesAck:
      if (type.equals("ack")) {
        sendDataUpdate(nowMs, false);
        return;
      }
      break;
    case PhoneSyncState::AwaitArtAck:
      if (type.equals("ack")) {
        char art[12] = {};
        root.getString("art", art, sizeof(art));
        ++stats_.coversSent;
        if (std::strcmp(art, "stale") == 0) ++stats_.coversStale;
        state_ = PhoneSyncState::Idle;
        return;
      }
      break;
    case PhoneSyncState::AwaitDataAck:
      if (type.equals("ack")) {
        int64_t rev = 0;
        root.getInt64("revision", rev);
        if (static_cast<uint32_t>(rev) != pendingSentRevision_) {
          fail("ack revision mismatch", nowMs);
          return;
        }
        ackedRevision_ = pendingSentRevision_;
        robotRevision_ = pendingSentRevision_;
        std::memcpy(robotSyncId_, syncId_, sizeof(robotSyncId_));
        hasAcked_ = true;
        lastSyncOk_ = true;
        lastError_ = "";
        ++stats_.syncs;
        state_ = PhoneSyncState::Idle;
        return;
      }
      break;
    default:
      return;  // late duplicate reply (e.g. after a retry): ignore
  }
  fail("unexpected reply", nowMs);
}

void SimPhone::update(uint32_t nowMs) {
  if (!link_) return;
  if (!link_->connected()) {  // link dropped (out of range)
    link_ = nullptr;
    state_ = PhoneSyncState::Disconnected;
    sending_ = false;
    asm_.reset();
    return;
  }
  // Outgoing frames (write with response: in order, as fast as the link takes them).
  uint8_t frame[proto::kMaxFrameSize];
  while (sending_ && enc_.active() && link_->canWrite()) {
    size_t n = enc_.next(frame);
    if (n == 0) break;
    link_->write(encCh_, frame, n);
    awaitSinceMs_ = nowMs;
  }
  // Incoming notifications.
  SimFrame f;
  while (link_ && link_->takeNotification(f)) {
    proto::FeedResult r = asm_.feed(f.data, f.len, nowMs);
    if (r == proto::FeedResult::Complete)
      onMessage(reinterpret_cast<const char*>(asm_.data()), asm_.length(), nowMs);
  }
  // Reply timeout -> resend the whole message (same tx; duplicates are safe).
  const bool waiting = state_ == PhoneSyncState::AwaitHello || state_ == PhoneSyncState::AwaitChanges ||
                       state_ == PhoneSyncState::AwaitChangesAck || state_ == PhoneSyncState::AwaitDataAck ||
                       state_ == PhoneSyncState::AwaitArtAck;
  if (waiting && !(sending_ && enc_.active()) && nowMs - awaitSinceMs_ > kReplyTimeoutMs) {
    if (attempts_ >= kMaxAttempts) {
      fail("timeout", nowMs);
    } else {
      ++attempts_;
      ++stats_.retries;
      enc_.begin(reinterpret_cast<const uint8_t*>(msg_), msgLen_, tx_, mtu_ > 3 ? mtu_ - 3u : 20u);
      sending_ = true;
      awaitSinceMs_ = nowMs;
    }
  }
  if (state_ == PhoneSyncState::Error && nowMs - errorSinceMs_ > kErrorRetryMs) startSync(nowMs);
  if (state_ == PhoneSyncState::Idle) {
    if (dirty_ && nowMs - dirtySinceMs_ >= debounceMs_) startSync(nowMs);
    else if (changesWanted_) {
      changesWanted_ = false;
      JsonWriter w(msg_, sizeof(msg_));
      w.beginObject().kv("type", "getChanges").endObject();
      state_ = PhoneSyncState::AwaitChanges;
      sendCommand(msg_, w.length(), nowMs);
    } else if (coverWanted_ != 0) {
      sendCover(nowMs);  // to-do sync first, then the cover
    }
  }
}

uint16_t SimPhone::testPixel(uint32_t key, int x, int y) {
  // Two-colour diagonal gradient from the key plus a light frame and a
  // checker block: obviously a test pattern, never mistaken for a cover.
  const uint8_t r0 = static_cast<uint8_t>(key), g0 = static_cast<uint8_t>(key >> 8), b0 = static_cast<uint8_t>(key >> 16);
  const int n = proto::kArtSize;
  if (x < 3 || y < 3 || x >= n - 3 || y >= n - 3) return packRGB565(230, 230, 230);
  if (x >= n / 2 - 12 && x < n / 2 + 12 && y >= n / 2 - 12 && y < n / 2 + 12)
    return ((x / 6 + y / 6) & 1) ? packRGB565(255, 255, 255) : packRGB565(20, 20, 20);
  const int t = (x + y) * 255 / (2 * n);
  return packRGB565(static_cast<uint8_t>((r0 * (255 - t) + 40 * t) / 255), static_cast<uint8_t>((g0 * (255 - t) + 120 * t) / 255),
                    static_cast<uint8_t>((b0 * (255 - t) + 230 * t) / 255));
}

void SimPhone::sendCover(uint32_t nowMs) {
  const uint32_t key = coverWanted_;
  coverWanted_ = 0;
  auto* m = reinterpret_cast<uint8_t*>(msg_);
  std::memcpy(m, proto::kArtMagic, 4);
  m[4] = proto::kArtVersion;
  char keyText[9];
  artworkKeyText(key, keyText);
  std::memcpy(m + 8, keyText, proto::kArtKeyLength);
  size_t len = proto::kArtHeaderSize;
  if (coverMode_ == SimCoverMode::NotFound) {
    m[5] = proto::kArtFormatNone;
    m[6] = proto::kArtReasonNotFound;
    m[7] = 0;
  } else {
    m[5] = proto::kArtFormatRgb565;
    m[6] = m[7] = static_cast<uint8_t>(proto::kArtSize);
    uint8_t* p = m + proto::kArtHeaderSize;
    for (int y = 0; y < proto::kArtSize; ++y)
      for (int x = 0; x < proto::kArtSize; ++x) {
        const uint16_t c = testPixel(key, x, y);
        *p++ = static_cast<uint8_t>(c);
        *p++ = static_cast<uint8_t>(c >> 8);
      }
    len += static_cast<size_t>(kArtPixels) * 2;
  }
  state_ = PhoneSyncState::AwaitArtAck;
  sendData(msg_, len, nowMs);
}

}  // namespace re
