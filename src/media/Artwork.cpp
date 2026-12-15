#include "Artwork.h"

#include <cstring>

namespace re {

namespace {
uint32_t fnvLower(uint32_t h, const char* s) {
  if (!s) return h;
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p; ++p) {
    unsigned char c = *p;
    if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c + 32);
    h ^= c;
    h *= 16777619u;
  }
  return h;
}
}  // namespace

uint32_t artworkKey(const char* artist, const char* album, const char* title) {
  const bool hasAlbum = album && album[0];
  const bool hasArtist = artist && artist[0];
  const bool hasTitle = title && title[0];
  if (!hasArtist && !hasAlbum && !hasTitle) return 0;
  uint32_t h = 2166136261u;
  h = fnvLower(h, artist);
  h ^= 0x0A;
  h *= 16777619u;
  h = fnvLower(h, hasAlbum ? album : title);
  return h == 0 ? 1 : h;
}

void artworkKeyText(uint32_t key, char out[9]) {
  static const char* const kHex = "0123456789abcdef";
  for (int i = 0; i < 8; ++i) out[i] = kHex[(key >> (28 - 4 * i)) & 0xF];
  out[8] = '\0';
}

bool parseArtworkKey(const char* text, size_t n, uint32_t& key) {
  if (n != proto::kArtKeyLength) return false;
  uint32_t k = 0;
  for (size_t i = 0; i < n; ++i) {
    const char c = text[i];
    int v = -1;
    if (c >= '0' && c <= '9') v = c - '0';
    else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
    if (v < 0) return false;
    k = k << 4 | static_cast<uint32_t>(v);
  }
  key = k;
  return true;
}

const char* artViewName(ArtView v) {
  switch (v) {
    case ArtView::NoTrack: return "no-track";
    case ArtView::Loading: return "loading";
    case ArtView::Ready: return "ready";
    case ArtView::Unavailable: return "unavailable";
  }
  return "";
}

bool ArtworkStore::isArtworkMessage(const uint8_t* msg, size_t len) {
  return msg && len >= 4 && std::memcmp(msg, proto::kArtMagic, 4) == 0;
}

int ArtworkStore::find(uint32_t key) const {
  if (key == 0) return -1;
  for (int i = 0; i < kArtSlots; ++i)
    if (m_.slots[i].key == key) return i;
  return -1;
}

int ArtworkStore::victim() const {
  int best = 0;
  for (int i = 0; i < kArtSlots; ++i) {
    if (m_.slots[i].key == 0) return i;
    if (m_.slots[i].key == current_) continue;  // never evict the shown cover
    if (m_.slots[best].key == current_ || m_.slots[i].usedAt < m_.slots[best].usedAt) best = i;
  }
  return best;
}

bool ArtworkStore::setCurrent(uint32_t key, uint32_t nowMs) {
  if (key != current_) {
    current_ = key;
    currentSince_ = nowMs;
    ++version_;
  }
  const int i = find(key);
  if (i >= 0) m_.slots[i].usedAt = nowMs;
  return needsCover();
}

bool ArtworkStore::needsCover() const { return current_ != 0 && find(current_) < 0; }

void ArtworkStore::setPeerCanSend(bool can, uint32_t nowMs) {
  if (can == peer_) return;
  peer_ = can;
  peerSince_ = nowMs;
  ++version_;
}

void ArtworkStore::setLocalFetch(bool active, uint32_t) {
  if (active == local_) return;
  local_ = active;
  ++version_;
}

ArtAccept ArtworkStore::storePixels(uint32_t key, const uint16_t* px, uint32_t nowMs) {
  if (key == 0 || !px) {
    ++rejected_;
    return ArtAccept::Invalid;
  }
  int slot = find(key);
  if (slot < 0) slot = victim();
  ArtworkSlot& s = m_.slots[slot];
  std::memcpy(s.px, px, sizeof(s.px));
  s.key = key;
  s.none = false;
  s.reason = 0;
  s.usedAt = nowMs;
  ++version_;
  ++received_;
  return key == current_ ? ArtAccept::Stored : ArtAccept::StoredNotCurrent;
}

ArtAccept ArtworkStore::accept(const uint8_t* msg, size_t len, uint32_t nowMs) {
  // Header: magic(4) version(1) format(1) width/reason(1) height(1) key(8)
  if (!isArtworkMessage(msg, len) || len < proto::kArtHeaderSize || msg[4] != proto::kArtVersion) {
    ++rejected_;
    return ArtAccept::Invalid;
  }
  uint32_t key = 0;
  if (!parseArtworkKey(reinterpret_cast<const char*>(msg + 8), proto::kArtKeyLength, key) || key == 0) {
    ++rejected_;
    return ArtAccept::Invalid;
  }
  const uint8_t format = msg[5];
  int slot = find(key);
  if (format == proto::kArtFormatNone) {
    if (len != proto::kArtHeaderSize) {
      ++rejected_;
      return ArtAccept::Invalid;
    }
    if (slot < 0) slot = victim();
    ArtworkSlot& s = m_.slots[slot];
    s.key = key;
    s.none = true;
    s.reason = msg[6];
    s.usedAt = nowMs;
    ++version_;
    ++received_;
    return ArtAccept::NoneStored;
  }
  const size_t want = proto::kArtHeaderSize + static_cast<size_t>(kArtPixels) * 2;
  if (format != proto::kArtFormatRgb565 || msg[6] != proto::kArtSize || msg[7] != proto::kArtSize || len != want) {
    ++rejected_;
    return ArtAccept::Invalid;
  }
  if (slot < 0) slot = victim();
  ArtworkSlot& s = m_.slots[slot];
  const uint8_t* p = msg + proto::kArtHeaderSize;
  for (int i = 0; i < kArtPixels; ++i) s.px[i] = static_cast<uint16_t>(p[2 * i] | (p[2 * i + 1] << 8));
  s.key = key;
  s.none = false;
  s.reason = 0;
  s.usedAt = nowMs;
  ++version_;
  ++received_;
  return key == current_ ? ArtAccept::Stored : ArtAccept::StoredNotCurrent;
}

ArtView ArtworkStore::view(uint32_t nowMs) const {
  if (current_ == 0) return ArtView::NoTrack;
  const int i = find(current_);
  if (i >= 0) return m_.slots[i].none ? ArtView::Unavailable : ArtView::Ready;
  // The robot fetches it itself: loading for as long as that takes.
  if (local_) return ArtView::Loading;
  if (!peer_) return ArtView::Unavailable;
  const uint32_t since = currentSince_ > peerSince_ ? currentSince_ : peerSince_;
  return nowMs - since < kArtLoadingTimeoutMs ? ArtView::Loading : ArtView::Unavailable;
}

const uint16_t* ArtworkStore::currentPixels() const {
  const int i = find(current_);
  return i >= 0 && !m_.slots[i].none ? m_.slots[i].px : nullptr;
}

}  // namespace re
