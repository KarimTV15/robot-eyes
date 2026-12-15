// Advertising payload layout and the robot-side connection states
// (PAIRING.md). Pure logic - what the radio and iOS do is tested on hardware.
#include <cstring>

#include "media/AmsParser.h"
#include "protocol_config.h"
#include "protocol_generated.h"
#include "sync/Advertising.h"
#include "sync/ConnectionPresence.h"
#include "test_framework.h"

using namespace re;

TEST_CASE("unit", adv_uuid_is_little_endian_on_air) {
  uint8_t u[16];
  REQUIRE(adv::uuid128("89D3502B-0F36-433A-8EF4-C502AD55F8DC", u));
  CHECK(u[0] == 0xDC && u[1] == 0xF8 && u[15] == 0x89 && u[14] == 0xD3);
  CHECK(!adv::uuid128("89D3502B-0F36-433A", u));
  CHECK(!adv::uuid128("zz", u));
}

TEST_CASE("unit", adv_payload_solicits_ams_and_fits) {
  adv::Payload a, s;
  REQUIRE(adv::build(a, s, true, proto::kServiceUuid, proto::kDeviceName));
  CHECK(a.len <= adv::kLegacyMax);
  CHECK(s.len <= adv::kLegacyMax);
  size_t n = 0;
  const uint8_t* flags = a.find(adv::kFlags, n);
  REQUIRE(flags != nullptr);
  CHECK(n == 1 && flags[0] == 0x06);
  uint8_t ams[16];
  REQUIRE(adv::uuid128(ams::kServiceUuid, ams));
  const uint8_t* sol = a.find(adv::kSolicit128, n);
  REQUIRE(sol != nullptr);
  CHECK(n == 16 && std::memcmp(sol, ams, 16) == 0);
  // Our service and the full name are in the scan response.
  uint8_t svc[16];
  REQUIRE(adv::uuid128(proto::kServiceUuid, svc));
  const uint8_t* s128 = s.find(adv::kComplete128, n);
  REQUIRE(s128 != nullptr);
  CHECK(n == 16 && std::memcmp(s128, svc, 16) == 0);
  const uint8_t* name = s.find(adv::kCompleteName, n);
  REQUIRE(name != nullptr);
  CHECK(n == std::strlen(proto::kDeviceName) && std::memcmp(name, proto::kDeviceName, n) == 0);
  const uint8_t* shortName = a.find(adv::kShortName, n);
  REQUIRE(shortName != nullptr);
  CHECK(n == 5 && std::memcmp(shortName, "Robot", 5) == 0);
}

TEST_CASE("unit", adv_payload_without_solicitation_keeps_old_layout) {
  adv::Payload a, s;
  REQUIRE(adv::build(a, s, false, proto::kServiceUuid, proto::kDeviceName));
  size_t n = 0;
  CHECK(a.find(adv::kComplete128, n) != nullptr);
  CHECK(a.find(adv::kSolicit128, n) == nullptr);
  CHECK(s.find(adv::kCompleteName, n) != nullptr);
}

TEST_CASE("unit", presence_six_states_and_timing) {
  ConnectionPresence p;
  p.begin(1000);
  p.update(false, false, false, 1000);
  CHECK(p.phase() == PresencePhase::NotConnected);  // nobody known yet
  CHECK(p.wantsFastAdvertising(1000));
  CHECK(!p.wantsFastAdvertising(1000 + proto::kAdvFastWindowMs + 1));
  // First connection: connecting until subscribed, then connected / syncing.
  p.onConnect(2000);
  p.update(true, false, false, 2000);
  CHECK(p.phase() == PresencePhase::Connecting);
  CHECK(!p.wantsFastAdvertising(2000));
  p.update(true, true, false, 2100);
  CHECK(p.phase() == PresencePhase::Connected);
  p.update(true, true, true, 2200);
  CHECK(p.phase() == PresencePhase::Syncing);
  // Signal lost: "verloren" for a few seconds, then waiting for the phone
  // (fast advertising first), and after the wait window "nicht verbunden".
  p.onDisconnect(50000);
  p.update(false, false, false, 50000);
  CHECK(p.phase() == PresencePhase::Lost);
  CHECK(p.wantsFastAdvertising(50000));
  p.update(false, false, false, 50000 + proto::kLostShowMs + 1);
  CHECK(p.phase() == PresencePhase::Reconnecting);
  CHECK(!p.wantsFastAdvertising(50000 + proto::kAdvFastWindowMs + 1));
  p.update(false, false, false, 50000 + proto::kReconnectWaitMs + 1);
  CHECK(p.phase() == PresencePhase::NotConnected);
  // Back in range: connected again.
  p.onConnect(60000 + proto::kReconnectWaitMs);
  p.update(true, true, false, 60001 + proto::kReconnectWaitMs);
  CHECK(p.phase() == PresencePhase::Connected);
  CHECK(p.connects() == 2 && p.losses() == 1);
  CHECK(std::strcmp(presenceLabel(PresencePhase::Reconnecting), "Erneuter Verbindungsversuch") == 0);
  CHECK(std::strcmp(presenceLabel(PresencePhase::Connecting), "Verbindung wird hergestellt") == 0);
}

TEST_CASE("unit", presence_known_phone_after_restart_and_duplicates) {
  ConnectionPresence p;
  p.begin(0);
  p.setKnownPhone(true);  // bond found in NVS at boot
  p.update(false, false, false, 10);
  CHECK(p.phase() == PresencePhase::Reconnecting);  // waits for the paired iPhone
  // Duplicate events never double count (one phone at a time).
  p.onConnect(100);
  p.onConnect(110);
  p.update(true, true, false, 120);
  p.onDisconnect(200);
  p.onDisconnect(210);
  p.update(false, false, false, 220);
  CHECK(p.connects() == 1);
  CHECK(p.losses() == 1);
  // A missed event is caught up by update().
  p.update(true, true, false, 300);
  CHECK(p.connects() == 2);
  CHECK(p.phase() == PresencePhase::Connected);
}
