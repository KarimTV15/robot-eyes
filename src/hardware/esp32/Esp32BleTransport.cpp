#include "Esp32BleTransport.h"

#include <Arduino.h>
#include <BLE.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <atomic>
#include <cstring>

#include "protocol_config.h"
#include "sync/Advertising.h"

// NimBLE host: bond store (persisted in NVS, CONFIG_BT_NIMBLE_NVS_PERSIST=y).
#include <host/ble_store.h>

namespace re {

namespace {

enum class Ev : uint8_t { Connect, Disconnect, Mtu, Subscribe, Write, Passkey, AuthDone };

struct BleEvent {
  Ev type;
  uint8_t channel;  // LinkChannel for Write
  uint16_t len;
  uint32_t value;  // mtu / subscribed / passkey / success
  uint8_t data[proto::kMaxFrameSize];
};

constexpr int kQueueDepth = 48;           // ~12 KB; a full 244-byte frame burst fits
constexpr uint16_t kPreferredMtu = 247;   // ATT MTU we ask for (frame = 244)
constexpr uint16_t kNoConn = 0xFFFF;

QueueHandle_t gQueue = nullptr;
std::atomic<uint32_t> gDropped{0};
std::atomic<uint16_t> gConn{kNoConn};  // the one central we talk to

BLEServer gServer;
BLECharacteristic gInfo, gCommand, gData, gAck, gStatus;

void post(const BleEvent& e) {
  // Never block the BLE host task for long; a lost frame is recovered by the
  // protocol (SEQ nack / timeout + retry).
  if (!gQueue || xQueueSend(gQueue, &e, pdMS_TO_TICKS(20)) != pdTRUE) gDropped.fetch_add(1);
}

void postSimple(Ev type, uint32_t value) {
  BleEvent e;
  e.type = type;
  e.channel = 0;
  e.len = 0;
  e.value = value;
  post(e);
}

void postWrite(LinkChannel ch, BLECharacteristic& chr, const BLEConnInfo& conn) {
  if (conn.getHandle() != gConn.load()) return;  // not our central
  size_t len = 0;
  const uint8_t* data = chr.getValue(&len);
  if (!data || len == 0) return;
  BleEvent e;
  e.type = Ev::Write;
  e.channel = static_cast<uint8_t>(ch);
  e.value = 0;
  e.len = static_cast<uint16_t>(len > sizeof(e.data) ? sizeof(e.data) : len);
  std::memcpy(e.data, data, e.len);
  if (len > sizeof(e.data)) e.len = 0xFFFF;  // oversized: let the assembler reject it
  post(e);
}

BLEPermission securedRead() {
  return proto::kBleRequireSecurity ? BLEPermission::ReadAuthenticated : BLEPermission::ReadOpen;
}
BLEPermission securedWrite() {
  return proto::kBleRequireSecurity ? BLEPermission::WriteAuthenticated : BLEPermission::WriteOpen;
}

}  // namespace

bool Esp32BleTransport::begin() {
  gQueue = xQueueCreate(kQueueDepth, sizeof(BleEvent));
  if (!gQueue) return false;

  BTStatus st = BLE.begin(proto::kDeviceName);
  if (!st) {
    Serial.printf("[ble] init failed: %s\n", st.toString());
    return false;
  }
  BLE.setMTU(kPreferredMtu);

  if (proto::kBleRequireSecurity) {
    // LE Secure Connections + MITM + bonding. The robot only has a display, so
    // it shows a random 6-digit passkey that is typed in on the iPhone.
    BLESecurity sec = BLE.getSecurity();
    sec.setIOCapability(BLEIOCapability::DisplayOnly);
    sec.setAuthenticationMode(true, true, true);
    sec.setRandomPassKey();
    sec.regenPassKeyOnConnect(true);
    sec.onPassKeyDisplay([](const BLEConnInfo&, uint32_t passKey) { postSimple(Ev::Passkey, passKey); });
    sec.onAuthenticationComplete([](const BLEConnInfo&, bool ok) { postSimple(Ev::AuthDone, ok ? 1u : 0u); });
  }

  gServer = BLE.createServer();
  if (!gServer) return false;
  gServer.onConnect([](BLEServer& server, const BLEConnInfo& conn) {
    uint16_t expected = kNoConn;
    if (!gConn.compare_exchange_strong(expected, conn.getHandle())) {
      server.disconnect(conn.getHandle());  // only one phone at a time
      return;
    }
    postSimple(Ev::Connect, conn.getMTU());
    // Ask the phone to encrypt right away (SMP Security Request). A bonded
    // iPhone re-encrypts silently; a new one shows the passkey dialog -
    // also when it connects from Settings > Bluetooth, where nothing else
    // would touch an encrypted attribute. AMS (music) needs it as well.
    if (proto::kBleRequireSecurity) BLE.getSecurity().startSecurity(conn.getHandle());
  });
  gServer.onDisconnect([](BLEServer&, const BLEConnInfo& conn, uint8_t) {
    uint16_t mine = conn.getHandle();
    if (gConn.compare_exchange_strong(mine, kNoConn)) postSimple(Ev::Disconnect, 0);
  });
  gServer.onMtuChanged([](BLEServer&, const BLEConnInfo& conn, uint16_t mtu) {
    if (conn.getHandle() == gConn.load()) postSimple(Ev::Mtu, mtu);
  });
  gServer.advertiseOnDisconnect(true);

  // 5 characteristics with CCCDs need ~16 attribute handles.
  BLEService svc = gServer.createService(BLEUUID(proto::kServiceUuid), 24);
  if (!svc) return false;
  gInfo = svc.createCharacteristic(BLEUUID(proto::kInfoUuid), BLEProperty::Read, BLEPermission::ReadOpen);
  gCommand = svc.createCharacteristic(BLEUUID(proto::kCommandUuid), BLEProperty::Write, securedWrite());
  gData = svc.createCharacteristic(BLEUUID(proto::kDataUuid), BLEProperty::Write, securedWrite());
  // Core 4.0 validates permissions against properties: a notify-only value
  // takes no read/write permission (the stack creates its CCCD). ACK frames
  // are only ever replies to COMMAND/DATA writes, which require the secured
  // link, so no task data reaches an unpaired central. STATUS reads are secured.
  gAck = svc.createCharacteristic(BLEUUID(proto::kAckUuid), BLEProperty::Notify, BLEPermission::None);
  gStatus = svc.createCharacteristic(BLEUUID(proto::kStatusUuid), BLEProperty::Read | BLEProperty::Notify,
                                     securedRead());
  if (!gInfo || !gCommand || !gData || !gAck || !gStatus) return false;

  gCommand.onWrite([](BLECharacteristic& c, const BLEConnInfo& conn) { postWrite(LinkChannel::Command, c, conn); });
  gData.onWrite([](BLECharacteristic& c, const BLEConnInfo& conn) { postWrite(LinkChannel::Data, c, conn); });
  gAck.onSubscribe([](BLECharacteristic&, const BLEConnInfo& conn, uint16_t sub) {
    if (conn.getHandle() == gConn.load()) postSimple(Ev::Subscribe, (sub & 0x0001) ? 1u : 0u);
  });

  if (!gServer.start()) return false;
  started_ = true;
  link_.setTransport(this);  // publishes INFO and STATUS values

  // A phone paired before (bond in NVS): the robot waits for it.
  const int bonds = bondCount();
  link_.presence().setKnownPhone(bonds > 0);

  // Advertising and scan response, built (and unit-tested) in Advertising.cpp.
  adv::Payload a, s;
  if (!adv::build(a, s, proto::kBleSolicitAms, proto::kServiceUuid, proto::kDeviceName)) {
    Serial.println("[ble] advertising payload does not fit");
    return false;
  }
  BLEAdvertisementData ad, sr;
  ad.addRaw(a.data, a.len);
  sr.addRaw(s.data, s.len);
  BLEAdvertising adv = BLE.getAdvertising();
  adv.setAdvertisementData(ad);
  adv.setScanResponseData(sr);
  if (!startAdvertising(true)) return false;
  Serial.printf("[ble] advertising as \"%s\" (%s link%s), %d paired phone(s)\n", proto::kDeviceName,
                proto::kBleRequireSecurity ? "encrypted, passkey" : "OPEN - debug build",
                proto::kBleSolicitAms ? ", AMS solicited for iOS Settings" : "", bonds);
  return true;
}

bool Esp32BleTransport::startAdvertising(bool fast) {
  BLEAdvertising adv = BLE.getAdvertising();
  const uint16_t ms = fast ? proto::kAdvFastIntervalMs : proto::kAdvSlowIntervalMs;
  adv.setInterval(ms, static_cast<uint16_t>(ms + ms / 8));
  const BTStatus st = adv.start();
  if (!st) {
    Serial.printf("[ble] advertising failed: %s\n", st.toString());
    return false;
  }
  fastAdv_ = fast;
  return true;
}

int Esp32BleTransport::bondCount() const {
  int n = 0;
  return ble_store_util_count(BLE_STORE_OBJ_TYPE_OUR_SEC, &n) == 0 ? n : 0;
}

void Esp32BleTransport::poll(uint32_t nowMs) {
  if (!gQueue) return;
  // Fast advertising right after boot or a drop, then slow (ConnectionPresence).
  // The library restarts advertising by itself after a disconnect; switching
  // speed restarts it with the new interval.
  if (started_ && gConn.load() == kNoConn) {
    const bool fast = link_.presence().wantsFastAdvertising(nowMs);
    if (fast != fastAdv_) startAdvertising(fast);
  } else if (started_ && !advWhileConnected_) {
    // Connected: the controller stopped advertising. Resume it slowly so a
    // browser app on the same iPhone (Bluefy) can find the robot; a second
    // phone that connects is turned away in onConnect. One attempt per
    // connection (a failure is logged once, never retried every frame).
    advWhileConnected_ = true;
    startAdvertising(false);
  }
  // A received list is being written to flash: keep further events queued
  // (in order) until the result is known and ACKed.
  if (link_.saveInProgress()) return;
  static BleEvent e;  // 256 bytes, keep it off the loop task stack
  // Bounded per call so a burst never stalls rendering.
  for (int i = 0; i < 32 && xQueueReceive(gQueue, &e, 0) == pdTRUE; ++i) {
    switch (e.type) {
      case Ev::Connect:
        link_.onConnect(static_cast<uint16_t>(e.value), nowMs);
        break;
      case Ev::Disconnect:
        advWhileConnected_ = false;  // the library restarts advertising itself
        link_.onDisconnect(nowMs);
        break;
      case Ev::Mtu:
        link_.onMtuChanged(static_cast<uint16_t>(e.value));
        break;
      case Ev::Subscribe:
        link_.onSubscribe(e.value != 0, nowMs);
        break;
      case Ev::Write:
        if (e.len == 0xFFFF) break;  // larger than any valid frame: ignore
        link_.onWrite(static_cast<LinkChannel>(e.channel), e.data, e.len, nowMs);
        break;
      case Ev::Passkey:
        link_.onPasskey(e.value, nowMs);
        break;
      case Ev::AuthDone:
        link_.onPairingComplete(e.value != 0, nowMs);
        if (e.value != 0) Serial.printf("[ble] paired, %d bond(s) stored\n", bondCount());
        break;
    }
  }
}

bool Esp32BleTransport::notifyAck(const uint8_t* frame, size_t len) {
  const uint16_t conn = gConn.load();
  if (conn == kNoConn) return true;  // nobody to send to: drop silently
  return static_cast<bool>(gAck.notify(conn, frame, len));
}

void Esp32BleTransport::setStatus(const uint8_t* value, size_t len, bool notify) {
  gStatus.setValue(value, len);
  const uint16_t conn = gConn.load();
  if (notify && conn != kNoConn && gStatus.isSubscribed(conn)) gStatus.notify(conn, value, len);
}

void Esp32BleTransport::setInfo(const char* json, size_t len) {
  gInfo.setValue(reinterpret_cast<const uint8_t*>(json), len);
}

uint32_t Esp32BleTransport::droppedEvents() const { return gDropped.load(); }

bool Esp32BleTransport::forgetBonds() {
  const bool ok = static_cast<bool>(BLE.getSecurity().deleteAllBonds());
  if (ok) link_.presence().setKnownPhone(false);
  return ok;
}

}  // namespace re
