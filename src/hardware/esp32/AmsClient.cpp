#include "AmsClient.h"

#include <Arduino.h>
#include <BLE.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <host/ble_gap.h>
#include <host/ble_gatt.h>
#include <host/ble_hs.h>
#include <host/ble_uuid.h>

#include <atomic>
#include <cstring>

#include "media/AmsParser.h"

namespace re {

namespace {

constexpr uint16_t kNoConn = 0xFFFF;
constexpr uint16_t kCccdUuid = 0x2902;
constexpr int kMaxAttempts = 3;
constexpr uint32_t kRetryMs = 4000;

// Everything below is touched by the BLE host task (callbacks) and the main
// loop (snapshot / send / update). The media state is guarded by gLock; the
// handles are written by the host task before status becomes Ready.
SemaphoreHandle_t gLock = nullptr;
StaticSemaphore_t gLockBuf;
MediaState gState;
std::atomic<uint32_t> gVersion{1};
std::atomic<uint32_t> gNotes{0};
std::atomic<int> gError{0};

std::atomic<uint16_t> gConn{kNoConn};
std::atomic<uint8_t> gStatus{static_cast<uint8_t>(MediaSourceStatus::Unavailable)};
std::atomic<int> gAttempts{0};
std::atomic<uint32_t> gLastAttemptMs{0};
std::atomic<bool> gBusy{false};  // a discovery chain is running

uint16_t gSvcStart = 0, gSvcEnd = 0;
uint16_t gRemoteCmd = 0, gEntityUpdate = 0, gEntityAttr = 0;
uint16_t gRemoteCccd = 0, gUpdateCccd = 0;
uint16_t gLastChrVal = 0;  // for mapping descriptors to characteristics
int gWriteStep = 0;

ble_uuid_any_t gSvcUuid, gRemoteUuid, gUpdateUuid, gAttrUuid;

void setStatus(MediaSourceStatus s) {
  gStatus.store(static_cast<uint8_t>(s));
  if (xSemaphoreTake(gLock, portMAX_DELAY) == pdTRUE) {
    gState.status = s;
    xSemaphoreGive(gLock);
  }
  gVersion.fetch_add(1);
}

void resetLink() {
  gConn.store(kNoConn);
  gBusy.store(false);
  gAttempts.store(0);
  gSvcStart = gSvcEnd = gRemoteCmd = gEntityUpdate = gEntityAttr = gRemoteCccd = gUpdateCccd = gLastChrVal = 0;
  gWriteStep = 0;
  if (xSemaphoreTake(gLock, portMAX_DELAY) == pdTRUE) {
    gState = MediaState{};  // forget everything the phone sent
    xSemaphoreGive(gLock);
  }
  setStatus(MediaSourceStatus::Unavailable);
}

void fail(int rc) {
  gError.store(rc);
  gBusy.store(false);
  setStatus(MediaSourceStatus::NotOffered);
}

// ---- the setup chain: CCCDs on, then register the entity attributes ----
int onWritten(uint16_t conn, const ble_gatt_error* err, ble_gatt_attr*, void*);

bool writeStep(uint16_t conn) {
  static const uint8_t kOn[2] = {0x01, 0x00};
  int rc = 0;
  switch (gWriteStep) {
    case 0:
      rc = ble_gattc_write_flat(conn, gUpdateCccd, kOn, sizeof(kOn), onWritten, nullptr);
      break;
    case 1:
      if (gRemoteCccd) {
        rc = ble_gattc_write_flat(conn, gRemoteCccd, kOn, sizeof(kOn), onWritten, nullptr);
        break;
      }
      ++gWriteStep;
      [[fallthrough]];
    case 2:
      rc = ble_gattc_write_flat(conn, gEntityUpdate, ams::kSubscribeTrack, sizeof(ams::kSubscribeTrack), onWritten,
                                nullptr);
      break;
    case 3:
      rc = ble_gattc_write_flat(conn, gEntityUpdate, ams::kSubscribePlayer, sizeof(ams::kSubscribePlayer),
                                onWritten, nullptr);
      break;
    default:
      gBusy.store(false);
      setStatus(MediaSourceStatus::Ready);
      Serial.println("[ams] subscribed to the iPhone's media service");
      return true;
  }
  if (rc != 0) {
    fail(rc);
    return false;
  }
  return true;
}

int onWritten(uint16_t conn, const ble_gatt_error* err, ble_gatt_attr*, void*) {
  if (err && err->status != 0) {
    Serial.printf("[ams] setup write %d failed: 0x%x\n", gWriteStep, err->status);
    fail(err->status);
    return 0;
  }
  ++gWriteStep;
  writeStep(conn);
  return 0;
}

// ---- discovery: service -> characteristics -> descriptors ----
int onDsc(uint16_t conn, const ble_gatt_error* err, uint16_t, const ble_gatt_dsc* dsc, void*) {
  if (err && err->status == 0 && dsc) {
    if (dsc->uuid.u.type == BLE_UUID_TYPE_16 && dsc->uuid.u16.value == kCccdUuid) {
      // A CCCD belongs to the closest characteristic value before it.
      uint16_t owner = 0;
      for (uint16_t v : {gRemoteCmd, gEntityUpdate, gEntityAttr})
        if (v && v < dsc->handle && v > owner) owner = v;
      if (owner == gRemoteCmd) gRemoteCccd = dsc->handle;
      else if (owner == gEntityUpdate) gUpdateCccd = dsc->handle;
    }
    return 0;
  }
  if (err && err->status == BLE_HS_EDONE) {
    if (!gUpdateCccd) {
      Serial.println("[ams] entity update has no CCCD");
      fail(BLE_HS_ENOENT);
      return 0;
    }
    gWriteStep = 0;
    writeStep(conn);
    return 0;
  }
  fail(err ? err->status : -1);
  return 0;
}

int onChr(uint16_t conn, const ble_gatt_error* err, const ble_gatt_chr* chr, void*) {
  if (err && err->status == 0 && chr) {
    if (ble_uuid_cmp(&chr->uuid.u, &gRemoteUuid.u) == 0) gRemoteCmd = chr->val_handle;
    else if (ble_uuid_cmp(&chr->uuid.u, &gUpdateUuid.u) == 0) gEntityUpdate = chr->val_handle;
    else if (ble_uuid_cmp(&chr->uuid.u, &gAttrUuid.u) == 0) gEntityAttr = chr->val_handle;
    return 0;
  }
  if (err && err->status == BLE_HS_EDONE) {
    if (!gEntityUpdate || !gRemoteCmd) {
      Serial.println("[ams] media service without the expected characteristics");
      fail(BLE_HS_ENOENT);
      return 0;
    }
    uint16_t first = gRemoteCmd < gEntityUpdate ? gRemoteCmd : gEntityUpdate;
    const int rc = ble_gattc_disc_all_dscs(conn, first, gSvcEnd, onDsc, nullptr);
    if (rc != 0) fail(rc);
    return 0;
  }
  fail(err ? err->status : -1);
  return 0;
}

int onSvc(uint16_t conn, const ble_gatt_error* err, const ble_gatt_svc* svc, void*) {
  if (err && err->status == 0 && svc) {
    gSvcStart = svc->start_handle;
    gSvcEnd = svc->end_handle;
    return 0;
  }
  if (err && err->status == BLE_HS_EDONE) {
    if (!gSvcEnd) {
      Serial.println("[ams] the phone offers no media service on this link");
      fail(BLE_HS_ENOENT);
      return 0;
    }
    const int rc = ble_gattc_disc_all_chrs(conn, gSvcStart, gSvcEnd, onChr, nullptr);
    if (rc != 0) fail(rc);
    return 0;
  }
  fail(err ? err->status : -1);
  return 0;
}

void startDiscovery(uint16_t conn, uint32_t nowMs) {
  bool expected = false;
  if (!gBusy.compare_exchange_strong(expected, true)) return;
  gAttempts.fetch_add(1);
  gLastAttemptMs.store(nowMs);
  gSvcStart = gSvcEnd = gRemoteCmd = gEntityUpdate = gEntityAttr = gRemoteCccd = gUpdateCccd = 0;
  setStatus(MediaSourceStatus::Searching);
  const int rc = ble_gattc_disc_svc_by_uuid(conn, &gSvcUuid.u, onSvc, nullptr);
  if (rc != 0) fail(rc);
}

// ---- GAP events (all connections; we only act on the phone's) ----
int onGap(void* raw, void*) {
  auto* ev = static_cast<ble_gap_event*>(raw);
  switch (ev->type) {
    case BLE_GAP_EVENT_ENC_CHANGE:
      // AMS needs an encrypted link; it is available once pairing is done.
      if (ev->enc_change.status == 0) {
        gConn.store(ev->enc_change.conn_handle);
        gAttempts.store(0);
        startDiscovery(ev->enc_change.conn_handle, millis());
      }
      break;
    case BLE_GAP_EVENT_DISCONNECT:
      if (ev->disconnect.conn.conn_handle == gConn.load()) resetLink();
      break;
    case BLE_GAP_EVENT_NOTIFY_RX: {
      if (ev->notify_rx.conn_handle != gConn.load() || !ev->notify_rx.om) break;
      const uint16_t h = ev->notify_rx.attr_handle;
      if (h != gEntityUpdate && h != gRemoteCmd) break;
      uint8_t buf[256];
      uint16_t len = OS_MBUF_PKTLEN(ev->notify_rx.om);
      if (len > sizeof(buf)) len = sizeof(buf);
      if (os_mbuf_copydata(ev->notify_rx.om, 0, len, buf) != 0) break;
      gNotes.fetch_add(1);
      bool changed = true;
      if (xSemaphoreTake(gLock, pdMS_TO_TICKS(20)) == pdTRUE) {
        if (h == gEntityUpdate) changed = ams::applyEntityUpdate(gState, buf, len, millis());
        else ams::applySupportedCommands(gState, buf, len);
        xSemaphoreGive(gLock);
      }
      if (changed) gVersion.fetch_add(1);
      break;
    }
    default:
      break;
  }
  return 0;
}

}  // namespace

bool AmsClient::begin() {
  gLock = xSemaphoreCreateMutexStatic(&gLockBuf);
  if (ble_uuid_from_str(&gSvcUuid, ams::kServiceUuid) != 0 ||
      ble_uuid_from_str(&gRemoteUuid, ams::kRemoteCommandUuid) != 0 ||
      ble_uuid_from_str(&gUpdateUuid, ams::kEntityUpdateUuid) != 0 ||
      ble_uuid_from_str(&gAttrUuid, ams::kEntityAttributeUuid) != 0) {
    Serial.println("[ams] bad UUID");
    return false;
  }
  const BTStatus st = BLE.setCustomGapHandler(onGap);
  if (!st) {
    Serial.printf("[ams] GAP listener failed: %s\n", st.toString());
    return false;
  }
  return true;
}

void AmsClient::update(uint32_t nowMs) {
  const uint16_t conn = gConn.load();
  if (conn == kNoConn || gBusy.load()) return;
  if (static_cast<MediaSourceStatus>(gStatus.load()) != MediaSourceStatus::NotOffered) return;
  // iOS may publish its services a moment after encryption: try again a
  // few times, then leave it.
  if (gAttempts.load() < kMaxAttempts && nowMs - gLastAttemptMs.load() >= kRetryMs) startDiscovery(conn, nowMs);
}

void AmsClient::snapshot(MediaState& out) const {
  if (!gLock || xSemaphoreTake(gLock, pdMS_TO_TICKS(5)) != pdTRUE) {
    out = MediaState{};
    return;
  }
  out = gState;
  xSemaphoreGive(gLock);
}

bool AmsClient::send(MediaCommand cmd) {
  const uint16_t conn = gConn.load();
  if (conn == kNoConn || !gRemoteCmd) return false;
  if (static_cast<MediaSourceStatus>(gStatus.load()) != MediaSourceStatus::Ready) return false;
  const uint8_t id = static_cast<uint8_t>(cmd);
  return ble_gattc_write_flat(conn, gRemoteCmd, &id, 1, nullptr, nullptr) == 0;
}

uint32_t AmsClient::notifications() const { return gNotes.load(); }
int AmsClient::lastError() const { return gError.load(); }
uint32_t AmsClient::version() const { return gVersion.load(); }

}  // namespace re
