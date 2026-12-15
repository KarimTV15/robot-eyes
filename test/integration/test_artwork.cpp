// Album covers (BLE_PROTOCOL.md 14, MEDIA_INTEGRATION.md): the robot's cover
// cache, the RART message, and the full path robot -> nowPlaying -> phone ->
// cover -> robot over the simulated BLE link with the real RobotLink. The
// phone side here is SimPhone (generated test patterns); the web app's own
// lookup and scaling are tested in webapp/test/artwork.test.ts.
#include <cstring>
#include <memory>
#include <vector>

#include "hardware/desktop/SimBle.h"
#include "media/Artwork.h"
#include "sync/RobotLink.h"
#include "test_framework.h"

using namespace re;

namespace {

std::vector<uint8_t> coverMsg(uint32_t key, uint8_t format = proto::kArtFormatRgb565, int size = proto::kArtSize) {
  std::vector<uint8_t> m(proto::kArtHeaderSize + (format == proto::kArtFormatNone ? 0 : size * size * 2));
  std::memcpy(m.data(), proto::kArtMagic, 4);
  m[4] = proto::kArtVersion;
  m[5] = format;
  m[6] = format == proto::kArtFormatNone ? proto::kArtReasonNotFound : static_cast<uint8_t>(size);
  m[7] = format == proto::kArtFormatNone ? 0 : static_cast<uint8_t>(size);
  char k[9];
  artworkKeyText(key, k);
  std::memcpy(m.data() + 8, k, 8);
  for (size_t i = proto::kArtHeaderSize; i < m.size(); ++i) m[i] = static_cast<uint8_t>(i * 7 + key);
  return m;
}

MediaState track(const char* title, const char* artist, const char* album) {
  MediaState m;
  m.status = MediaSourceStatus::Ready;
  m.hasTrack = true;
  std::snprintf(m.title, sizeof(m.title), "%s", title);
  std::snprintf(m.artist, sizeof(m.artist), "%s", artist);
  std::snprintf(m.album, sizeof(m.album), "%s", album);
  m.playback = PlaybackState::Playing;
  return m;
}

struct ArtWorld {
  MemoryFileStore store;
  std::unique_ptr<RobotLinkMemory> mem = std::make_unique<RobotLinkMemory>();
  std::unique_ptr<ArtworkMemory> artMem = std::make_unique<ArtworkMemory>();
  ArtworkStore art{*artMem};
  std::unique_ptr<RobotLink> robot;
  std::unique_ptr<SimBleLink> link;
  SimPhone phone{0xA11CEu};
  uint32_t now = 1000;

  ArtWorld() {
    robot = std::make_unique<RobotLink>(*mem, store);
    robot->setArtwork(&art);
    robot->begin(now, 0x1234u);
    link = std::make_unique<SimBleLink>(*robot);
    phone.setCoverMode(SimCoverMode::TestPattern);
    phone.loadSample(now);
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
  bool until(uint32_t ms, bool (*cond)(ArtWorld&)) {
    for (uint32_t t = 0; t < ms; t += 10) {
      step();
      if (cond(*this)) return true;
    }
    return cond(*this);
  }
  void connectAndSync() {
    phone.connect(*link, 185, now);
    run(3000);
  }
  bool coverIs(uint32_t key) const {
    const uint16_t* px = art.currentPixels();
    if (!px || art.currentKey() != key) return false;
    for (int y = 0; y < proto::kArtSize; ++y)
      for (int x = 0; x < proto::kArtSize; ++x)
        if (px[y * proto::kArtSize + x] != SimPhone::testPixel(key, x, y)) return false;
    return true;
  }
};

}  // namespace

// ------------------------------------------------------------------ unit --

TEST_CASE("unit", artwork_key_stable_and_same_as_web_app) {
  // Same values as webapp/test/artwork.test.ts (one algorithm, two languages).
  const uint32_t k = artworkKey("The Beatles", "Abbey Road", "Come Together");
  CHECK(k == 0xb59610f7u);
  CHECK(artworkKey("the beatles", "ABBEY ROAD", "Something") == k);  // album, not title
  CHECK(artworkKey("Sängerin Ä", "", "Lied Ö") == 0x8cbed1ccu);       // no album: title
  CHECK(artworkKey("", "", "") == 0);
  char t[9];
  artworkKeyText(k, t);
  CHECK(std::strcmp(t, "b59610f7") == 0);
  uint32_t back = 0;
  CHECK(parseArtworkKey(t, 8, back) && back == k);
  CHECK(!parseArtworkKey("B59610F7", 8, back));  // lower-case hex only
  CHECK(!parseArtworkKey("b59610f", 7, back));
}

TEST_CASE("unit", artwork_store_rejects_anything_malformed) {
  auto mem = std::make_unique<ArtworkMemory>();
  ArtworkStore a(*mem);
  a.setCurrent(0x1234u, 0);
  auto good = coverMsg(0x1234u);
  auto bad = good;
  bad[0] = 'X';
  CHECK(a.accept(bad.data(), bad.size(), 1) == ArtAccept::Invalid);  // magic
  bad = good;
  bad[4] = 9;
  CHECK(a.accept(bad.data(), bad.size(), 1) == ArtAccept::Invalid);  // version
  bad = good;
  bad[6] = 64;
  CHECK(a.accept(bad.data(), bad.size(), 1) == ArtAccept::Invalid);  // size
  bad = good;
  bad.pop_back();
  CHECK(a.accept(bad.data(), bad.size(), 1) == ArtAccept::Invalid);  // length
  bad = good;
  bad[9] = 'Z';
  CHECK(a.accept(bad.data(), bad.size(), 1) == ArtAccept::Invalid);  // key
  bad = good;
  bad[5] = 7;
  CHECK(a.accept(bad.data(), bad.size(), 1) == ArtAccept::Invalid);  // format
  auto none = coverMsg(0x1234u, proto::kArtFormatNone);
  none.push_back(0);
  CHECK(a.accept(none.data(), none.size(), 1) == ArtAccept::Invalid);  // "none" with payload
  CHECK(a.rejected() == 7);
  CHECK(a.currentPixels() == nullptr);  // nothing stored from bad data
  CHECK(a.accept(good.data(), good.size(), 2) == ArtAccept::Stored);
  CHECK(a.currentPixels() != nullptr);
  CHECK(a.currentPixels()[0] == static_cast<uint16_t>(good[16] | good[17] << 8));  // little endian
}

TEST_CASE("unit", artwork_views_and_cache_eviction) {
  auto mem = std::make_unique<ArtworkMemory>();
  ArtworkStore a(*mem);
  CHECK(a.view(0) == ArtView::NoTrack);
  a.setCurrent(1, 0);
  CHECK(a.view(0) == ArtView::Unavailable);  // no app that sends covers
  a.setPeerCanSend(true, 100);
  CHECK(a.view(200) == ArtView::Loading);
  CHECK(a.view(100 + kArtLoadingTimeoutMs + 1) == ArtView::Unavailable);  // gave up waiting
  auto n = coverMsg(1, proto::kArtFormatNone);
  CHECK(a.accept(n.data(), n.size(), 300) == ArtAccept::NoneStored);
  CHECK(a.view(300) == ArtView::Unavailable);
  CHECK(!a.needsCover());  // "no cover" is remembered, not asked again
  // Fill the cache with five covers while #2 is shown: #2 survives.
  a.setCurrent(2, 400);
  for (uint32_t k = 2; k <= 6; ++k) {
    auto m = coverMsg(k);
    a.accept(m.data(), m.size(), 400 + k);
  }
  CHECK(a.view(500) == ArtView::Ready);
  a.setCurrent(2, 600);
  CHECK(a.currentPixels() != nullptr);
  a.setCurrent(6, 700);
  CHECK(a.view(700) == ArtView::Ready);
  a.setCurrent(1, 800);  // oldest ("none" for #1) was evicted
  CHECK(a.needsCover());
}

// ----------------------------------------------------------- integration --

TEST_CASE("integration", cover_full_path_and_cache) {
  ArtWorld w;
  w.connectAndSync();
  REQUIRE(w.phone.inSync());
  CHECK(w.robot->peerSendsArtwork());
  const MediaState a = track("Come Together", "The Beatles", "Abbey Road");
  const uint32_t ka = artworkKey(a.artist, a.album, a.title);
  w.robot->setNowPlaying(a, w.now);
  CHECK(w.art.view(w.now) == ArtView::Loading);
  REQUIRE(w.until(5000, [](ArtWorld& x) { return x.art.view(x.now) == ArtView::Ready; }));
  CHECK(w.coverIs(ka));
  CHECK(w.phone.lastNowPlayingKey() == ka);
  // Same album, next song: no new transfer.
  w.robot->setNowPlaying(track("Something", "The Beatles", "Abbey Road"), w.now);
  w.run(1000);
  CHECK(w.phone.stats().coversSent == 1);
  CHECK(w.art.view(w.now) == ArtView::Ready);
  // Another album, then back: the first comes from the cache.
  const MediaState b = track("Song", "Band", "Anderes Album");
  w.robot->setNowPlaying(b, w.now);
  REQUIRE(w.until(5000, [](ArtWorld& x) { return x.art.view(x.now) == ArtView::Ready; }));
  CHECK(w.coverIs(artworkKey(b.artist, b.album, b.title)));
  w.robot->setNowPlaying(a, w.now);
  CHECK(w.art.view(w.now) == ArtView::Ready);
  w.run(1000);
  CHECK(w.phone.stats().coversSent == 2);
  CHECK(w.robot->state().count == w.phone.liveCount());  // the to-do list is untouched
}

TEST_CASE("integration", cover_track_change_during_transfer) {
  ArtWorld w;
  w.connectAndSync();
  const MediaState a = track("A", "Artist A", "Album A");
  const MediaState b = track("B", "Artist B", "Album B");
  const uint32_t ka = artworkKey(a.artist, a.album, a.title), kb = artworkKey(b.artist, b.album, b.title);
  w.robot->setNowPlaying(a, w.now);
  REQUIRE(w.until(2000, [](ArtWorld& x) { return x.phone.syncState() == PhoneSyncState::AwaitArtAck; }));
  w.step();
  w.robot->setNowPlaying(b, w.now);  // skip while A is on its way
  REQUIRE(w.until(8000, [](ArtWorld& x) { return x.art.view(x.now) == ArtView::Ready; }));
  CHECK(w.coverIs(kb));  // B is shown, never A's picture for B
  CHECK(w.phone.stats().coversStale == 1);
  CHECK(w.phone.stats().coversSent == 2);
  w.robot->setNowPlaying(a, w.now);  // A was kept in the cache
  CHECK(w.coverIs(ka));
}

TEST_CASE("integration", cover_interrupted_transfer_recovers_after_reconnect) {
  ArtWorld w;
  w.connectAndSync();
  const int tasks = w.robot->state().count;
  const MediaState a = track("A", "Artist A", "Album A");
  w.link->cutAfter(30);  // link drops after 30 more frames (mid-cover)
  w.robot->setNowPlaying(a, w.now);
  w.run(2000);
  CHECK(!w.link->connected());
  CHECK(w.art.view(w.now) == ArtView::Unavailable);  // no half picture, nothing stored
  CHECK(w.art.received() == 0);
  CHECK(w.robot->state().count == tasks);  // to-do list untouched
  w.phone.connect(*w.link, 185, w.now);    // back in range
  REQUIRE(w.until(8000, [](ArtWorld& x) { return x.art.view(x.now) == ArtView::Ready; }));
  CHECK(w.coverIs(artworkKey(a.artist, a.album, a.title)));
}

TEST_CASE("integration", cover_corrupted_frame_is_retried) {
  ArtWorld w;
  w.connectAndSync();
  const MediaState a = track("A", "Artist A", "Album A");
  w.robot->setNowPlaying(a, w.now);
  REQUIRE(w.until(2000, [](ArtWorld& x) { return x.phone.syncState() == PhoneSyncState::AwaitArtAck; }));
  w.link->corruptNextFrame();
  REQUIRE(w.until(10000, [](ArtWorld& x) { return x.art.view(x.now) == ArtView::Ready; }));
  CHECK(w.coverIs(artworkKey(a.artist, a.album, a.title)));
  CHECK(w.robot->stats().nacks >= 1);
}

TEST_CASE("integration", cover_not_found_and_old_app) {
  {
    ArtWorld w;
    w.phone.setCoverMode(SimCoverMode::NotFound);
    w.connectAndSync();
    w.robot->setNowPlaying(track("A", "Artist A", "Album A"), w.now);
    w.run(3000);
    CHECK(w.art.view(w.now) == ArtView::Unavailable);  // "Kein Cover verfügbar"
    CHECK(w.phone.stats().coversSent == 1);
    w.run(30000);
    CHECK(w.phone.stats().coversSent == 1);  // not asked again and again
  }
  {
    ArtWorld w;  // an app without cover support (no caps in hello)
    w.phone.setCoverMode(SimCoverMode::Off);
    w.connectAndSync();
    w.robot->setNowPlaying(track("A", "Artist A", "Album A"), w.now);
    w.run(2000);
    CHECK(!w.robot->peerSendsArtwork());
    CHECK(w.phone.lastNowPlayingKey() == 0);  // no nowPlaying events for old apps
    CHECK(w.art.view(w.now) == ArtView::Unavailable);
    CHECK(w.phone.inSync());
  }
}

TEST_CASE("integration", cover_transfer_is_not_a_todo_sync) {
  ArtWorld w;
  w.connectAndSync();
  w.robot->setNowPlaying(track("A", "Artist A", "Album A"), w.now);
  bool sawSyncing = false;
  for (int i = 0; i < 300 && w.art.view(w.now) != ArtView::Ready; ++i) {
    w.step();
    if (w.robot->indicator() == SyncIndicator::Syncing) sawSyncing = true;
  }
  CHECK(w.art.view(w.now) == ArtView::Ready);
  CHECK(!sawSyncing);  // the robot keeps showing "Verbunden"
  // A to-do change right after still syncs normally.
  w.phone.addTask("Nach dem Cover", TaskPriority::High, 0, w.now);
  w.run(3000);
  CHECK(w.phone.inSync());
  CHECK(w.robot->state().count == w.phone.liveCount());
}
