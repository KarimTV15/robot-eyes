#include "DualSlotStore.h"

#include <cstdio>
#include <cstring>

#include "../protocol/Crc32.h"
#include "../protocol/FrameCodec.h"

namespace re {

namespace {
constexpr uint8_t kMagic[4] = {'R', 'S', 'L', '1'};
}

DualSlotStore::DualSlotStore(IRawFiles& files, const char* directory, uint8_t* scratch, size_t scratchSize)
    : files_(files), dir_(directory ? directory : ""), scratch_(scratch), scratchSize_(scratchSize) {}

void DualSlotStore::slotPath(const char* name, char slot, char* out, size_t cap) const {
  std::snprintf(out, cap, "%s/%s.%c", dir_, name, slot);
}

bool DualSlotStore::loadSlot(const char* name, char slot, uint32_t& gen, uint8_t* out, size_t cap, size_t& len) {
  char path[96];
  slotPath(name, slot, path, sizeof(path));
  size_t n = 0;
  if (!files_.readFile(path, scratch_, scratchSize_, n)) return false;
  if (n < kHeaderSize || std::memcmp(scratch_, kMagic, 4) != 0) return false;
  gen = proto::getU32(scratch_ + 4);
  const uint32_t payloadLen = proto::getU32(scratch_ + 8);
  const uint32_t crc = proto::getU32(scratch_ + 12);
  if (payloadLen != n - kHeaderSize) return false;  // torn / truncated write
  if (proto::crc32(scratch_ + kHeaderSize, payloadLen) != crc) return false;
  len = payloadLen;
  if (out) {
    if (payloadLen > cap) return false;
    std::memcpy(out, scratch_ + kHeaderSize, payloadLen);
  }
  return true;
}

bool DualSlotStore::read(const char* name, uint8_t* buffer, size_t capacity, size_t& length) {
  uint32_t genA = 0, genB = 0;
  size_t lenA = 0, lenB = 0;
  const bool a = loadSlot(name, 'a', genA, nullptr, 0, lenA);
  const bool b = loadSlot(name, 'b', genB, nullptr, 0, lenB);
  if (!a && !b) return false;
  // Newest valid slot first (generation comparison is wrap-safe).
  char first = 'a', second = 'b';
  if (!a || (b && static_cast<int32_t>(genB - genA) > 0)) {
    first = 'b';
    second = 'a';
  }
  uint32_t gen = 0;
  if (loadSlot(name, first, gen, buffer, capacity, length)) {
    lastGen_ = gen;
    return true;
  }
  if ((first == 'a' ? b : a) && loadSlot(name, second, gen, buffer, capacity, length)) {
    lastGen_ = gen;
    return true;
  }
  return false;
}

bool DualSlotStore::writeAtomic(const char* name, const uint8_t* data, size_t length) {
  if (kHeaderSize + length > scratchSize_) return false;
  uint32_t genA = 0, genB = 0;
  size_t lenA = 0, lenB = 0;
  const bool a = loadSlot(name, 'a', genA, nullptr, 0, lenA);
  const bool b = loadSlot(name, 'b', genB, nullptr, 0, lenB);
  // Overwrite the slot that does NOT hold the newest valid content.
  char target = 'a';
  uint32_t newest = 0;
  if (a && b) {
    const bool bNewer = static_cast<int32_t>(genB - genA) > 0;
    target = bNewer ? 'a' : 'b';
    newest = bNewer ? genB : genA;
  } else if (a) {
    target = 'b';
    newest = genA;
  } else if (b) {
    target = 'a';
    newest = genB;
  }
  const uint32_t gen = newest + 1;
  std::memcpy(scratch_, kMagic, 4);
  proto::putU32(scratch_ + 4, gen);
  proto::putU32(scratch_ + 8, static_cast<uint32_t>(length));
  proto::putU32(scratch_ + 12, proto::crc32(data, length));
  std::memcpy(scratch_ + kHeaderSize, data, length);
  char path[96];
  slotPath(name, target, path, sizeof(path));
  if (!files_.writeFile(path, scratch_, kHeaderSize + length)) return false;
  // Verify by reading back: only report success if the new slot is intact.
  uint32_t check = 0;
  size_t n = 0;
  if (!loadSlot(name, target, check, nullptr, 0, n) || check != gen || n != length) return false;
  lastGen_ = gen;
  return true;
}

}  // namespace re
