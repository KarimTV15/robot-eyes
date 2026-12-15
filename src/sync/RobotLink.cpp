#include "RobotLink.h"

#include <cstdio>
#include <cstring>

#include "../protocol/Crc32.h"

namespace re {

using proto::FeedResult;
using proto::JsonArrayIter;
using proto::JsonType;
using proto::JsonView;
using proto::JsonWriter;

const char* syncIndicatorName(SyncIndicator s) {
  switch (s) {
    case SyncIndicator::Offline: return "offline";
    case SyncIndicator::Connected: return "connected";
    case SyncIndicator::Syncing: return "syncing";
    case SyncIndicator::Synced: return "synced";
    case SyncIndicator::Error: return "error";
  }
  return "?";
}

namespace {

constexpr uint32_t kSyncingTimeoutMs = 6000;   // "syncing" indicator falls back after this
constexpr uint32_t kPairingTimeoutMs = 60000;  // passkey overlay hides after this
constexpr uint32_t kSaveRetryMs = 5000;

// Truncates UTF-8 text to at most maxBytes without splitting a character.
void truncateUtf8(char* s, size_t maxBytes) {
  size_t n = std::strlen(s);
  if (n <= maxBytes) return;
  n = maxBytes;
  while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
  s[n] = '\0';
}

}  // namespace

RobotLink::RobotLink(RobotLinkMemory& mem, IFileStore& store)
    : m_(mem),
      store_(store),
      cur_(&mem.stateA),
      work_(&mem.stateB),
      cmdAsm_(mem.command, sizeof(mem.command)),
      dataAsm_(mem.data, sizeof(mem.data)) {}

bool RobotLink::begin(uint32_t nowMs, uint32_t randomSeed) {
  presence_.begin(nowMs);
  size_t len = 0;
  bool ok = false;
  if (store_.read(todocodec::kFileName, m_.scratch, sizeof(m_.scratch), len)) {
    ok = todocodec::decode(m_.scratch, len, *cur_);
    if (!ok) cur_->reset();
  } else {
    cur_->reset();
    ok = true;  // nothing stored yet: a fresh robot
  }
  if (cur_->storeId[0] == '\0') {
    uint32_t x = randomSeed ? randomSeed : 0x9E3779B9u;
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 16; ++i) {
      x ^= x << 13;
      x ^= x >> 17;
      x ^= x << 5;
      cur_->storeId[i] = hex[(x >> 7) & 15];
    }
    cur_->storeId[16] = '\0';
    if (!save(*cur_)) storageError_ = true;
  }
  *work_ = *cur_;
  ++contentVersion_;
  publishInfo();
  publishStatus(false);
  return ok;
}

// ------------------------------------------------------------- transport --
void RobotLink::onConnect(uint16_t attMtu, uint32_t nowMs) {
  presence_.onConnect(nowMs);
  peerArt_ = false;
  mediaEventQueued_ = false;
  state_ = LinkState::Connected;
  mtu_ = attMtu < 23 ? 23 : attMtu;
  subscribed_ = false;
  syncing_ = false;
  syncedThisConnection_ = false;
  cmdAsm_.reset();
  dataAsm_.reset();
  reply_.busy = false;
  event_.busy = false;
  eventQueued_ = false;
  frameHeld_ = false;
  publishStatus(false);
}

void RobotLink::onDisconnect(uint32_t nowMs) {
  presence_.onDisconnect(nowMs);
  peerArt_ = false;
  mediaEventQueued_ = false;
  if (art_) art_->setPeerCanSend(false, nowMs);
  state_ = LinkState::Idle;
  subscribed_ = false;
  syncing_ = false;
  cmdAsm_.reset();
  dataAsm_.reset();
  reply_.busy = false;
  event_.busy = false;
  eventQueued_ = false;
  frameHeld_ = false;
  pairing_ = false;
  publishStatus(false);
}

void RobotLink::onMtuChanged(uint16_t attMtu) { mtu_ = attMtu < 23 ? 23 : attMtu; }

void RobotLink::onSubscribe(bool subscribed, uint32_t nowMs) {
  static_cast<void>(nowMs);
  if (state_ == LinkState::Idle) return;
  subscribed_ = subscribed;
  state_ = subscribed ? LinkState::Ready : LinkState::Connected;
  publishStatus(true);
  if (subscribed && cur_->pendingCount > 0) queueChangesAvailable();
}

void RobotLink::onPasskey(uint32_t passkey, uint32_t nowMs) {
  pairing_ = true;
  passkey_ = passkey;
  pairingSinceMs_ = nowMs;
  publishStatus(true);
}

void RobotLink::onPairingComplete(bool success, uint32_t nowMs) {
  static_cast<void>(nowMs);
  if (success) presence_.setKnownPhone(true);  // bonded: wait for this phone
  pairing_ = false;
  publishStatus(true);
}

void RobotLink::onWrite(LinkChannel ch, const uint8_t* data, size_t len, uint32_t nowMs) {
  if (state_ == LinkState::Idle) return;
  ++stats_.framesIn;
  proto::FrameAssembler& as = ch == LinkChannel::Command ? cmdAsm_ : dataAsm_;
  FeedResult r = as.feed(data, len, nowMs);
  // A cover is not a to-do sync: the robot keeps showing "Verbunden".
  // (The first frame always carries the 4-byte magic.)
  const bool cover = ch == LinkChannel::Data && dataAsm_.active() && ArtworkStore::isArtworkMessage(dataAsm_.data(), 4);
  if (ch == LinkChannel::Data && dataAsm_.active() && !cover && state_ == LinkState::Ready) {
    state_ = LinkState::Receiving;
    syncing_ = true;
    syncingSinceMs_ = nowMs;
  }
  handleFeed(ch, r, as, nowMs);
}

void RobotLink::handleFeed(LinkChannel ch, FeedResult r, proto::FrameAssembler& as, uint32_t nowMs) {
  switch (r) {
    case FeedResult::Incomplete:
    case FeedResult::Duplicate:
    case FeedResult::Ignored:
      return;
    case FeedResult::Gap:
      sendNack(as.txId(), "SEQ", as.expectedSeq());
      return;
    case FeedResult::BadLength:
      sendNack(as.txId(), "LENGTH");
      break;
    case FeedResult::TooLarge:
      sendNack(as.txId(), "TOO_LARGE");
      break;
    case FeedResult::BadCrc:
      sendNack(as.txId(), "CRC");
      break;
    case FeedResult::Complete:
      ++stats_.messagesIn;
      if (ch == LinkChannel::Data && ArtworkStore::isArtworkMessage(as.data(), as.length()))
        handleArtwork(as.txId(), as.data(), as.length(), nowMs);
      else
        handleMessage(ch, as.txId(), as.crc(), reinterpret_cast<const char*>(as.data()), as.length(), nowMs);
      break;
  }
  if (state_ == LinkState::Receiving && !dataAsm_.active())
    state_ = subscribed_ ? LinkState::Ready : LinkState::Connected;
}

// -------------------------------------------------------------- messages --
void RobotLink::handleMessage(LinkChannel ch, uint8_t tx, uint32_t crc, const char* json, size_t len,
                              uint32_t nowMs) {
  JsonView root = proto::jsonParse(json, len);
  if (!root.valid() || root.type() != JsonType::Object) {
    sendNack(tx, "PARSE");
    return;
  }
  JsonView type;
  if (!root.get("type", type) || type.type() != JsonType::String) {
    sendNack(tx, "PARSE");
    return;
  }
  if (ch == LinkChannel::Command) {
    if (type.equals("hello")) handleHello(tx, root, nowMs);
    else if (type.equals("getChanges")) handleGetChanges(tx);
    else if (type.equals("changesAck")) handleChangesAck(tx, root, nowMs);
    else sendNack(tx, "UNKNOWN_TYPE");
    return;
  }
  // DATA channel: duplicate of the last applied message -> re-acknowledge.
  if (lastDataValid_ && tx == lastDataTx_ && crc == lastDataCrc_) {
    ++stats_.duplicates;
    markSynced(nowMs);
    sendAck(tx, true);
    return;
  }
  if (type.equals("snapshot")) handleSnapshot(tx, crc, root, nowMs);
  else if (type.equals("delta")) handleDelta(tx, crc, root, nowMs);
  else sendNack(tx, "UNKNOWN_TYPE");
}

void RobotLink::handleHello(uint8_t tx, const JsonView& root, uint32_t nowMs) {
  int64_t v = 0;
  if (!root.getInt64("v", v)) {
    sendNack(tx, "PARSE");
    return;
  }
  if (v != proto::kProtocolVersion) {
    sendNack(tx, "VERSION");
    return;
  }
  int64_t t = 0;
  if (root.getInt64("time", t) && t > 0) {
    timeOffset_ = t - static_cast<int64_t>(nowMs);
    hasTime_ = true;
  }
  int64_t tz = 0;
  if (root.getInt64("tzOffsetMin", tz) && tz >= -14 * 60 && tz <= 14 * 60) tzOffsetMin_ = static_cast<int32_t>(tz);
  syncing_ = true;
  syncingSinceMs_ = nowMs;
  // Optional capabilities of the app (older apps send none).
  JsonView caps;
  bool art = false;
  if (root.get("caps", caps) && caps.type() == JsonType::Array) {
    proto::JsonArrayIter it(caps);
    JsonView c;
    while (it.next(c))
      if (c.type() == JsonType::String && c.equals("artwork")) art = true;
  }
  if (art != peerArt_) {
    peerArt_ = art;
    if (art_) art_->setPeerCanSend(art, nowMs);
  }

  JsonWriter w(reinterpret_cast<char*>(m_.reply), sizeof(m_.reply));
  w.beginObject()
      .kv("type", "hello")
      .kv("tx", static_cast<int64_t>(tx))
      .kv("v", static_cast<int64_t>(proto::kProtocolVersion))
      .kv("storeId", cur_->storeId)
      .kv("syncId", cur_->hasSnapshot ? cur_->syncId : "")
      .kv("revision", static_cast<int64_t>(cur_->hasSnapshot ? cur_->revision : 0))
      .kv("pending", static_cast<int64_t>(cur_->pendingCount))
      .kv("taskCount", static_cast<int64_t>(cur_->count))
      .kv("frame", static_cast<int64_t>(frameSize()))  // largest frame the robot accepts on this link
      .kv("artSize", static_cast<int64_t>(art_ ? proto::kArtSize : 0))  // 0 = no covers
      .endObject();
  if (w.ok()) queueReply(w.length());
  // Tell a cover-capable app what is playing right away.
  if (peerArt_ && art_ && npKey_ != 0) queueNowPlaying();
}

void RobotLink::handleGetChanges(uint8_t tx) {
  JsonWriter w(reinterpret_cast<char*>(m_.reply), sizeof(m_.reply));
  w.beginObject().kv("type", "changes").kv("tx", static_cast<int64_t>(tx)).key("changes").beginArray();
  for (int i = 0; i < cur_->pendingCount; ++i) {
    const TodoChange& c = cur_->pending[i];
    w.beginObject()
        .kv("seq", static_cast<int64_t>(c.seq))
        .kv("id", c.id)
        .kvb("completed", c.completed)
        .kv("changedAt", c.changedAt)
        .kv("baseEditedAt", c.baseEditedAt)
        .endObject();
  }
  w.endArray().endObject();
  if (w.ok()) queueReply(w.length());
  else sendNack(tx, "TOO_LARGE");
}

void RobotLink::handleChangesAck(uint8_t tx, const JsonView& root, uint32_t nowMs) {
  int64_t upTo = 0;
  if (!root.getInt64("upTo", upTo) || upTo < 0) {
    sendNack(tx, "PARSE");
    return;
  }
  bool any = false;
  for (int i = 0; i < cur_->pendingCount; ++i)
    if (cur_->pending[i].seq <= static_cast<uint64_t>(upTo)) any = true;
  if (!any) {  // already acknowledged earlier (duplicate) -> idempotent
    sendAck(tx, false);
    return;
  }
  *work_ = *cur_;
  work_->ackPending(static_cast<uint32_t>(upTo));
  startSave(*work_, SaveKind::ChangesAck, tx, 0, nowMs);
}

const char* RobotLink::parseTask(const JsonView& v, TodoTask& t, bool& deleted) {
  if (v.type() != JsonType::Object) return "PARSE";
  if (!v.getString("id", t.id, sizeof(t.id)) || !isValidTaskId(t.id)) return "PARSE";
  if (!v.getString("title", m_.text, sizeof(m_.text))) return "PARSE";
  truncateUtf8(m_.text, proto::kMaxTitleBytes);
  std::memcpy(t.title, m_.text, std::strlen(m_.text) + 1);
  if (!v.getBool("completed", t.completed)) return "PARSE";
  char prio[12];
  if (!v.getString("priority", prio, sizeof(prio)) || !priorityFromName(prio, t.priority)) return "PARSE";
  bool isNull = true;
  if (!v.getNullableInt64("dueDate", t.dueDate, isNull)) return "PARSE";
  if (isNull) t.dueDate = 0;
  if (!v.getInt64("updatedAt", t.updatedAt)) return "PARSE";
  if (!v.getInt64("editedAt", t.editedAt)) t.editedAt = t.updatedAt;  // optional, defaults to updatedAt
  int64_t del = 0;
  if (!v.getNullableInt64("deletedAt", del, isNull)) return "PARSE";
  deleted = !isNull;
  return nullptr;
}

void RobotLink::handleSnapshot(uint8_t tx, uint32_t crc, const JsonView& root, uint32_t nowMs) {
  int64_t rev = 0;
  JsonView tasks;
  if (!root.getString("syncId", m_.text, sizeof(m_.text)) || m_.text[0] == '\0' ||
      std::strlen(m_.text) > static_cast<size_t>(proto::kIdLength) || !root.getInt64("revision", rev) || rev < 0 ||
      rev > 0xFFFFFFFFLL || !root.get("tasks", tasks) || tasks.type() != JsonType::Array) {
    sendNack(tx, "PARSE");
    return;
  }
  *work_ = *cur_;
  std::memcpy(work_->syncId, m_.text, std::strlen(m_.text) + 1);
  work_->revision = static_cast<uint32_t>(rev);
  work_->clearTasks();
  JsonArrayIter it(tasks);
  JsonView item;
  TodoTask t;
  while (it.next(item)) {
    bool deleted = false;
    if (const char* err = parseTask(item, t, deleted)) {
      sendNack(tx, err);
      return;
    }
    if (deleted) continue;
    if (!work_->upsert(t)) {
      sendNack(tx, "TOO_MANY_TASKS");
      return;
    }
  }
  work_->hasSnapshot = true;
  work_->overlayPending();
  state_ = LinkState::Saving;
  startSave(*work_, SaveKind::Snapshot, tx, crc, nowMs);
}

void RobotLink::handleDelta(uint8_t tx, uint32_t crc, const JsonView& root, uint32_t nowMs) {
  int64_t base = 0, rev = 0;
  JsonView ups, dels;
  if (!root.getString("syncId", m_.text, sizeof(m_.text)) || !root.getInt64("baseRevision", base) ||
      !root.getInt64("revision", rev) || base < 0 || rev < base || rev > 0xFFFFFFFFLL || !root.get("upserts", ups) ||
      ups.type() != JsonType::Array || !root.get("deletes", dels) || dels.type() != JsonType::Array) {
    sendNack(tx, "PARSE");
    return;
  }
  if (!cur_->hasSnapshot || std::strcmp(m_.text, cur_->syncId) != 0) {
    sendNack(tx, "BASE_MISMATCH");
    return;
  }
  if (static_cast<uint32_t>(rev) == cur_->revision && base <= rev) {
    // Already at this revision (ack was lost, or an empty "confirm" delta):
    // idempotent success.
    ++stats_.duplicates;
    markSynced(nowMs);
    lastDataValid_ = true;
    lastDataTx_ = tx;
    lastDataCrc_ = crc;
    sendAck(tx, true);
    return;
  }
  if (static_cast<uint32_t>(base) != cur_->revision) {
    sendNack(tx, "BASE_MISMATCH");
    return;
  }
  *work_ = *cur_;
  JsonArrayIter it(ups);
  JsonView item;
  TodoTask t;
  while (it.next(item)) {
    bool deleted = false;
    if (const char* err = parseTask(item, t, deleted)) {
      sendNack(tx, err);
      return;
    }
    if (deleted) {
      work_->remove(t.id);
    } else if (!work_->upsert(t)) {
      sendNack(tx, "TOO_MANY_TASKS");
      return;
    }
  }
  JsonArrayIter dit(dels);
  char id[proto::kIdLength + 1];
  while (dit.next(item)) {
    if (!item.asString(id, sizeof(id)) || !isValidTaskId(id)) {
      sendNack(tx, "PARSE");
      return;
    }
    work_->remove(id);
  }
  work_->revision = static_cast<uint32_t>(rev);
  work_->overlayPending();
  state_ = LinkState::Saving;
  startSave(*work_, SaveKind::Delta, tx, crc, nowMs);
}

void RobotLink::markSynced(uint32_t nowMs) {
  lastSyncMs_ = nowMs ? nowMs : 1;
  syncing_ = false;
  syncedThisConnection_ = true;
}

void RobotLink::commitWork(uint32_t nowMs) {
  TodoState* t = cur_;
  cur_ = work_;
  work_ = t;
  ++contentVersion_;
  saveDue_ = false;
  markSynced(nowMs);
  storageError_ = false;
  state_ = state_ == LinkState::Idle ? LinkState::Idle : (subscribed_ ? LinkState::Ready : LinkState::Connected);
  publishStatus(true);
}

// ------------------------------------------------------------- replies --
void RobotLink::sendAck(uint8_t tx, bool withRevision) {
  JsonWriter w(reinterpret_cast<char*>(m_.reply), sizeof(m_.reply));
  w.beginObject().kv("type", "ack").kv("tx", static_cast<int64_t>(tx)).kvb("ok", true);
  if (withRevision) w.kv("revision", static_cast<int64_t>(cur_->revision));
  w.endObject();
  queueReply(w.length());
}

void RobotLink::sendNack(uint8_t tx, const char* code, int resume) {
  ++stats_.nacks;
  stats_.lastNack = code;
  JsonWriter w(reinterpret_cast<char*>(m_.reply), sizeof(m_.reply));
  w.beginObject().kv("type", "nack").kv("tx", static_cast<int64_t>(tx)).kv("code", code);
  if (resume >= 0) w.kv("resume", static_cast<int64_t>(resume));
  w.endObject();
  queueReply(w.length());
}

uint8_t RobotLink::nextTx() {
  if (++txCounter_ == 0) txCounter_ = 1;
  return txCounter_;
}

bool RobotLink::queueReply(size_t len) {
  if (state_ == LinkState::Idle || len == 0) return false;
  // A reply replaces an unfinished older one (the phone will retry).
  if (frameHeld_ && !frameHeldIsEvent_) frameHeld_ = false;
  reply_.enc.begin(m_.reply, len, nextTx(), frameSize());
  reply_.busy = true;
  pump();
  return true;
}

void RobotLink::queueChangesAvailable() {
  if (state_ == LinkState::Idle || !subscribed_) return;
  eventQueued_ = true;
  pump();
}

void RobotLink::queueNowPlaying() {
  if (state_ == LinkState::Idle || !subscribed_ || !peerArt_ || !art_) return;
  mediaEventQueued_ = true;
  pump();
}

// Builds the next event from the current state (so a burst of changes sends
// only the latest). changesAvailable first: to-do sync has priority.
size_t RobotLink::buildEvent() {
  JsonWriter w(reinterpret_cast<char*>(m_.event), sizeof(m_.event));
  if (eventQueued_) {
    eventQueued_ = false;
    w.beginObject().kv("type", "changesAvailable").kv("pending", static_cast<int64_t>(cur_->pendingCount)).endObject();
    return w.ok() ? w.length() : 0;
  }
  if (mediaEventQueued_) {
    mediaEventQueued_ = false;
    char key[9];
    artworkKeyText(npKey_, key);
    w.beginObject().kv("type", "nowPlaying").kv("key", npKey_ ? key : "");
    if (npKey_) {
      w.kv("title", npTitle_).kv("artist", npArtist_).kv("album", npAlbum_);
      w.kvb("simulated", npSimulated_).kvb("needArt", art_ && art_->needsCover());
      w.kv("artSize", static_cast<int64_t>(proto::kArtSize));
    }
    w.endObject();
    return w.ok() ? w.length() : 0;
  }
  return 0;
}

void RobotLink::setNowPlaying(const MediaState& m, uint32_t nowMs) {
  const bool real = m.status == MediaSourceStatus::Ready || m.status == MediaSourceStatus::Simulated;
  const uint32_t key = real && m.hasTrack ? artworkKey(m.artist, m.album, m.title) : 0;
  const bool sim = m.status == MediaSourceStatus::Simulated;
  if (key == npKey_ && sim == npSimulated_) return;
  npKey_ = key;
  npSimulated_ = sim;
  std::snprintf(npTitle_, sizeof(npTitle_), "%s", key ? m.title : "");
  std::snprintf(npArtist_, sizeof(npArtist_), "%s", key ? m.artist : "");
  std::snprintf(npAlbum_, sizeof(npAlbum_), "%s", key ? m.album : "");
  if (art_) art_->setCurrent(key, nowMs);
  queueNowPlaying();
}

void RobotLink::handleArtwork(uint8_t tx, const uint8_t* msg, size_t len, uint32_t nowMs) {
  if (!art_) {
    sendNack(tx, "UNKNOWN_TYPE");
    return;
  }
  const ArtAccept r = art_->accept(msg, len, nowMs);
  if (r == ArtAccept::Invalid) {
    sendNack(tx, "PARSE");
    return;
  }
  // "stale": stored, but the track changed meanwhile (kept in the cache).
  JsonWriter w(reinterpret_cast<char*>(m_.reply), sizeof(m_.reply));
  w.beginObject()
      .kv("type", "ack")
      .kv("tx", static_cast<int64_t>(tx))
      .kvb("ok", true)
      .kv("art", r == ArtAccept::StoredNotCurrent ? "stale" : r == ArtAccept::NoneStored ? "none" : "stored")
      .endObject();
  if (w.ok()) queueReply(w.length());
}

void RobotLink::pump() {
  if (!tx_ || state_ == LinkState::Idle) return;
  for (int i = 0; i < 32; ++i) {
    if (!frameHeld_) {
      Outgoing* o = nullptr;
      // Never interleave two messages: finish the one in progress first.
      if (event_.busy && event_.enc.nextSeq() > 0) o = &event_;
      else if (reply_.busy) o = &reply_;
      else if (event_.busy) o = &event_;
      else if (eventQueued_ || mediaEventQueued_) {
        eventLen_ = buildEvent();
        if (eventLen_ == 0) continue;
        event_.enc.begin(m_.event, eventLen_, nextTx(), frameSize());
        event_.busy = true;
        continue;
      }
      if (!o) return;
      size_t n = o->enc.next(frameBuf_);
      if (n == 0) {
        o->busy = false;
        continue;
      }
      frameHeld_ = true;
      frameHeldLen_ = n;
      frameHeldIsEvent_ = o == &event_;
    }
    if (!tx_->notifyAck(frameBuf_, frameHeldLen_)) return;  // congested: retry later
    frameHeld_ = false;
    ++stats_.framesOut;
  }
}

// -------------------------------------------------------------- update --
void RobotLink::update(uint32_t nowMs) {
  uint8_t tx = 0;
  if (cmdAsm_.checkTimeout(nowMs, tx)) sendNack(tx, "TIMEOUT");
  if (dataAsm_.checkTimeout(nowMs, tx)) {
    sendNack(tx, "TIMEOUT");
    if (state_ == LinkState::Receiving) state_ = subscribed_ ? LinkState::Ready : LinkState::Connected;
  }
  if (syncing_ && nowMs - syncingSinceMs_ > kSyncingTimeoutMs && !dataAsm_.active()) syncing_ = false;
  if (pairing_ && nowMs - pairingSinceMs_ > kPairingTimeoutMs) pairing_ = false;
  if (saving_ != SaveKind::None) {
    const int r = store_.pollWrite();
    if (r >= 0) finishSave(r == 1, nowMs);
  } else if (saveDue_ && static_cast<int32_t>(nowMs - saveAtMs_) >= 0) {
    saveDue_ = false;  // a toggle during the write sets it again
    startSave(*cur_, SaveKind::Background, 0, 0, nowMs);
  }
  pump();
  presence_.update(connected(), state_ == LinkState::Ready || state_ == LinkState::Receiving ||
                                    state_ == LinkState::Saving,
                   indicator() == SyncIndicator::Syncing, nowMs);
}

// ------------------------------------------------------------------ UI --
bool RobotLink::toggleCompleted(const char* id, uint32_t nowMs) {
  // A received list is being stored and replaces cur_ when done; a toggle
  // now would be lost. The write takes well under a second.
  if (saving_ != SaveKind::None && saving_ != SaveKind::Background) return false;
  if (!cur_->recordToggle(id, unixNowMs(nowMs))) return false;
  ++contentVersion_;
  saveDue_ = true;
  saveAtMs_ = nowMs + proto::kSaveDebounceMs;
  publishStatus(true);
  queueChangesAvailable();
  return true;
}

SyncIndicator RobotLink::indicator() const {
  if (storageError_) return SyncIndicator::Error;
  if (state_ == LinkState::Idle) return SyncIndicator::Offline;
  if (syncing_ || state_ == LinkState::Receiving || state_ == LinkState::Saving) return SyncIndicator::Syncing;
  if (syncedThisConnection_) return SyncIndicator::Synced;
  return SyncIndicator::Connected;
}

// ------------------------------------------------------------- storage --
bool RobotLink::save(const TodoState& s) {
  ++stats_.saves;
  const size_t n = todocodec::encode(s, m_.scratch, sizeof(m_.scratch));
  if (n == 0 || !store_.writeAtomic(todocodec::kFileName, m_.scratch, n)) {
    ++stats_.saveFailures;
    return false;
  }
  return true;
}

void RobotLink::startSave(const TodoState& s, SaveKind kind, uint8_t tx, uint32_t crc, uint32_t nowMs) {
  ++stats_.saves;
  saving_ = kind;
  savingTx_ = tx;
  savingCrc_ = crc;
  const size_t n = todocodec::encode(s, m_.scratch, sizeof(m_.scratch));
  const int r = n == 0 ? 0 : store_.beginWriteAtomic(todocodec::kFileName, m_.scratch, n);
  if (r >= 0) finishSave(r == 1, nowMs);  // finished at once (desktop, tests)
}

void RobotLink::finishSave(bool ok, uint32_t nowMs) {
  const SaveKind kind = saving_;
  const uint8_t tx = savingTx_;
  saving_ = SaveKind::None;
  if (!ok) ++stats_.saveFailures;
  switch (kind) {
    case SaveKind::None:
      return;
    case SaveKind::Background:
      storageError_ = !ok;
      if (!ok) {
        saveDue_ = true;
        saveAtMs_ = nowMs + kSaveRetryMs;
      }
      publishStatus(true);
      return;
    case SaveKind::ChangesAck:
      if (!ok) {
        sendNack(tx, "STORAGE");
        return;
      }
      commitWork(nowMs);
      sendAck(tx, false);
      return;
    case SaveKind::Snapshot:
    case SaveKind::Delta:
      if (!ok) {
        state_ = state_ == LinkState::Idle ? LinkState::Idle : (subscribed_ ? LinkState::Ready : LinkState::Connected);
        sendNack(tx, "STORAGE");
        return;
      }
      if (kind == SaveKind::Snapshot) ++stats_.snapshots;
      else ++stats_.deltas;
      commitWork(nowMs);
      lastDataValid_ = true;
      lastDataTx_ = tx;
      lastDataCrc_ = savingCrc_;
      sendAck(tx, true);
      return;
  }
}

void RobotLink::publishStatus(bool notify) {
  if (!tx_) return;
  uint8_t v[proto::kStatusSize];
  v[0] = 1;
  v[1] = static_cast<uint8_t>(state_);
  v[2] = static_cast<uint8_t>((cur_->hasSnapshot ? 1 : 0) | (storageError_ ? 2 : 0) | (pairing_ ? 4 : 0));
  v[3] = static_cast<uint8_t>(cur_->pendingCount > 255 ? 255 : cur_->pendingCount);
  proto::putU32(v + 4, cur_->revision);
  tx_->setStatus(v, sizeof(v), notify && subscribed_);
}

void RobotLink::publishInfo() {
  if (!tx_) return;
  char buf[200];
  JsonWriter w(buf, sizeof(buf));
  w.beginObject()
      .kv("p", proto::kProtocolName)
      .kv("v", static_cast<int64_t>(proto::kProtocolVersion))
      .kv("fw", proto::kFirmwareVersion)
      .kv("storeId", cur_->storeId)
      .kv("name", proto::kDeviceName)
      .kv("maxTasks", static_cast<int64_t>(proto::kMaxTasks))
      .kv("maxTitle", static_cast<int64_t>(proto::kMaxTitleBytes))
      .endObject();
  if (w.ok()) tx_->setInfo(buf, w.length());
}

}  // namespace re
