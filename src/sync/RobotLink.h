// Robot-side synchronization engine (BLE_PROTOCOL.md). Platform independent:
// the BLE transport (ESP32 GATT server, emulator, tests) feeds it events
// from the main loop and implements IBleTx. No heap allocation.
#pragma once

#include <cstddef>
#include <cstdint>

#include "../protocol/FrameCodec.h"
#include "../protocol/Json.h"
#include "../todo/TodoModel.h"
#include "../todo/TodoStorage.h"
#include "ConnectionPresence.h"
#include "../media/Artwork.h"
#include "../media/Media.h"
#include "protocol_config.h"

namespace re {

enum class LinkChannel : uint8_t { Command = 0, Data = 1 };

// Link state as reported in the STATUS characteristic.
enum class LinkState : uint8_t { Idle = 0, Connected = 1, Ready = 2, Receiving = 3, Saving = 4 };

// What the robot UI shows.
enum class SyncIndicator : uint8_t { Offline, Connected, Syncing, Synced, Error };
const char* syncIndicatorName(SyncIndicator s);

class IBleTx {
 public:
  virtual ~IBleTx() = default;
  // Send one frame as an ACK notification. Return false if the stack is
  // congested; the frame is retried on the next update().
  virtual bool notifyAck(const uint8_t* frame, size_t len) = 0;
  // Update the STATUS value (and notify subscribers if notify == true).
  virtual void setStatus(const uint8_t* value, size_t len, bool notify) = 0;
  // Set the INFO value.
  virtual void setInfo(const char* json, size_t len) = 0;
};

// All working memory of the link (~120 KB). Allocate once: static on the
// desktop, PSRAM on the ESP32.
struct RobotLinkMemory {
  TodoState stateA;
  TodoState stateB;
  uint8_t data[proto::kMaxMessageSize];
  uint8_t command[proto::kMaxCommandSize];
  uint8_t reply[proto::kMaxReplySize];
  uint8_t event[768];  // changesAvailable / nowPlaying (titles up to ~250 bytes)
  uint8_t scratch[24 * 1024];  // >= todocodec::maxEncodedSize()
  char text[512];              // string unescape buffer
};

struct RobotLinkStats {
  uint32_t framesIn = 0;
  uint32_t messagesIn = 0;
  uint32_t framesOut = 0;
  uint32_t nacks = 0;
  uint32_t duplicates = 0;
  uint32_t snapshots = 0;
  uint32_t deltas = 0;
  uint32_t saves = 0;
  uint32_t saveFailures = 0;
  const char* lastNack = "";
};

class RobotLink {
 public:
  RobotLink(RobotLinkMemory& mem, IFileStore& store);

  void setTransport(IBleTx* tx) {
    tx_ = tx;
    publishInfo();
    publishStatus(false);
  }
  // Loads the last snapshot (or creates a fresh store id). Returns false if
  // the stored data was unreadable (the robot then starts empty).
  bool begin(uint32_t nowMs, uint32_t randomSeed);

  // ---- transport events (call from the main loop) ----
  void onConnect(uint16_t attMtu, uint32_t nowMs);
  void onDisconnect(uint32_t nowMs);
  void onMtuChanged(uint16_t attMtu);
  void onSubscribe(bool subscribed, uint32_t nowMs);
  void onWrite(LinkChannel ch, const uint8_t* data, size_t len, uint32_t nowMs);
  void onPasskey(uint32_t passkey, uint32_t nowMs);
  void onPairingComplete(bool success, uint32_t nowMs);

  // Timeouts, debounced saving, outgoing frames. Call every loop iteration.
  void update(uint32_t nowMs);

  // ---- UI ----
  const TodoState& state() const { return *cur_; }
  // Increments whenever the visible task list changes.
  uint32_t contentVersion() const { return contentVersion_; }
  // Toggle completion on the robot (protocol section 8).
  bool toggleCompleted(const char* id, uint32_t nowMs);
  SyncIndicator indicator() const;
  LinkState linkState() const { return state_; }
  bool connected() const { return state_ != LinkState::Idle; }
  bool everSynced() const { return lastSyncMs_ != 0 || cur_->hasSnapshot; }
  uint32_t lastSyncMs() const { return lastSyncMs_; }
  bool pairingActive() const { return pairing_; }
  uint32_t passkey() const { return passkey_; }
  bool hasTime() const { return hasTime_; }
  int64_t unixNowMs(uint32_t nowMs) const { return hasTime_ ? timeOffset_ + nowMs : 0; }
  int32_t tzOffsetMinutes() const { return tzOffsetMin_; }
  bool storageError() const { return storageError_; }
  // Album covers (optional): the phone app sends them for the track the
  // robot reports in nowPlaying events.
  void setArtwork(ArtworkStore* art) { art_ = art; }
  ArtworkStore* artwork() const { return art_; }
  // The music on the phone changed (from AMS / the simulator). Cheap when
  // nothing changed; call it whenever the media version changes.
  void setNowPlaying(const MediaState& m, uint32_t nowMs);
  bool peerSendsArtwork() const { return peerArt_; }
  // Connection state for the robot UI (six German states) and advertising.
  const ConnectionPresence& presence() const { return presence_; }
  ConnectionPresence& presence() { return presence_; }
  // A received list is being written to flash. Transports stop handing in
  // new BLE events until it is done (the phone waits for the ACK anyway).
  bool saveInProgress() const { return saving_ != SaveKind::None; }
  const RobotLinkStats& stats() const { return stats_; }
  uint16_t attMtu() const { return mtu_; }

 private:
  // What to do when an asynchronous save has finished.
  enum class SaveKind : uint8_t { None, ChangesAck, Snapshot, Delta, Background };

  struct Outgoing {
    proto::FrameEncoder enc;
    bool busy = false;
  };

  void handleFeed(LinkChannel ch, proto::FeedResult r, proto::FrameAssembler& as, uint32_t nowMs);
  void handleMessage(LinkChannel ch, uint8_t tx, uint32_t crc, const char* json, size_t len, uint32_t nowMs);
  void handleHello(uint8_t tx, const proto::JsonView& root, uint32_t nowMs);
  void handleGetChanges(uint8_t tx);
  void handleChangesAck(uint8_t tx, const proto::JsonView& root, uint32_t nowMs);
  void handleSnapshot(uint8_t tx, uint32_t crc, const proto::JsonView& root, uint32_t nowMs);
  void handleDelta(uint8_t tx, uint32_t crc, const proto::JsonView& root, uint32_t nowMs);
  // Parses one task object. Returns an error code or nullptr; deleted is set
  // for tombstones.
  const char* parseTask(const proto::JsonView& v, TodoTask& out, bool& deleted);
  void sendNack(uint8_t tx, const char* code, int resume = -1);
  void sendAck(uint8_t tx, bool withRevision);
  bool queueReply(size_t len);
  void queueChangesAvailable();
  void queueNowPlaying();
  size_t buildEvent();
  void handleArtwork(uint8_t tx, const uint8_t* msg, size_t len, uint32_t nowMs);
  void pump();
  bool save(const TodoState& s);
  // Starts writing `s`; finishSave runs now or from update() when done.
  void startSave(const TodoState& s, SaveKind kind, uint8_t tx, uint32_t crc, uint32_t nowMs);
  void finishSave(bool ok, uint32_t nowMs);
  void commitWork(uint32_t nowMs);
  void markSynced(uint32_t nowMs);
  void publishStatus(bool notify);
  void publishInfo();
  size_t frameSize() const { return proto::clampFrameSize(mtu_ > 3 ? mtu_ - 3u : 20u); }
  uint8_t nextTx();

  RobotLinkMemory& m_;
  IFileStore& store_;
  IBleTx* tx_ = nullptr;
  TodoState* cur_;
  TodoState* work_;
  proto::FrameAssembler cmdAsm_;
  proto::FrameAssembler dataAsm_;
  Outgoing reply_;
  Outgoing event_;
  bool eventQueued_ = false;      // changesAvailable wanted
  bool mediaEventQueued_ = false;  // nowPlaying wanted
  bool peerArt_ = false;           // the app said it sends covers (hello caps)
  ArtworkStore* art_ = nullptr;
  uint32_t npKey_ = 0;
  bool npSimulated_ = false;
  char npTitle_[96] = {};
  char npArtist_[80] = {};
  char npAlbum_[80] = {};
  size_t eventLen_ = 0;
  uint8_t frameBuf_[proto::kMaxFrameSize] = {};
  bool frameHeld_ = false;  // frameBuf_ holds a frame that could not be sent yet
  size_t frameHeldLen_ = 0;
  bool frameHeldIsEvent_ = false;

  LinkState state_ = LinkState::Idle;
  bool subscribed_ = false;
  uint16_t mtu_ = 23;
  uint8_t txCounter_ = 0;
  // last applied DATA message, for duplicate detection
  bool lastDataValid_ = false;
  uint8_t lastDataTx_ = 0;
  uint32_t lastDataCrc_ = 0;

  uint32_t contentVersion_ = 1;
  uint32_t lastSyncMs_ = 0;
  bool syncing_ = false;
  uint32_t syncingSinceMs_ = 0;
  bool syncedThisConnection_ = false;
  bool hasTime_ = false;
  int64_t timeOffset_ = 0;
  int32_t tzOffsetMin_ = 0;
  bool pairing_ = false;
  ConnectionPresence presence_;
  uint32_t passkey_ = 0;
  uint32_t pairingSinceMs_ = 0;
  SaveKind saving_ = SaveKind::None;
  uint8_t savingTx_ = 0;
  uint32_t savingCrc_ = 0;
  bool saveDue_ = false;
  uint32_t saveAtMs_ = 0;
  bool storageError_ = false;
  RobotLinkStats stats_;
};

}  // namespace re
