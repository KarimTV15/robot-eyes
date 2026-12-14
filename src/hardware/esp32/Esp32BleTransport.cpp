#include "Esp32BleTransport.h"

#include <Arduino.h>
#include <BLE.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <atomic>
#include <cstring>

#include "protocol_config.h"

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

  BLEAdvertising adv = BLE.getAdvertising();
  adv.addServiceUUID(BLEUUID(proto::kServiceUuid));
  adv.setScanResponse(true);  // name goes into the scan response
  adv.setName(proto::kDeviceName);
  st = adv.start();
  if (!st) {
    Serial.printf("[ble] advertising failed: %s\n", st.toString());
    return false;
  }
  Serial.printf("[ble] advertising as \"%s\" (%s link)\n", proto::kDeviceName,
                proto::kBleRequireSecurity ? "encrypted, passkey" : "OPEN - debug build");
  return true;
}

void Esp32BleTransport::poll(uint32_t nowMs) {
  if (!gQueue) return;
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

bool Esp32BleTransport::forgetBonds() { return static_cast<bool>(BLE.getSecurity().deleteAllBonds()); }

}  // namespace re
