#include "TodoStorage.h"

#include <cstring>

#include "../protocol/Crc32.h"
#include "../protocol/FrameCodec.h"

namespace re {
namespace todocodec {

namespace {

constexpr uint16_t kVersion = 1;

class Out {
 public:
  Out(uint8_t* p, size_t cap) : p_(p), cap_(cap) {}
  void u8(uint8_t v) { put(&v, 1); }
  void u16(uint16_t v) {
    uint8_t b[2];
    proto::putU16(b, v);
    put(b, 2);
  }
  void u32(uint32_t v) {
    uint8_t b[4];
    proto::putU32(b, v);
    put(b, 4);
  }
  void i64(int64_t v) {
    u32(static_cast<uint32_t>(static_cast<uint64_t>(v)));
    u32(static_cast<uint32_t>(static_cast<uint64_t>(v) >> 32));
  }
  void str(const char* s, size_t maxLen) {
    size_t n = std::strlen(s);
    if (n > maxLen) n = maxLen;
    u8(static_cast<uint8_t>(n));
    put(reinterpret_cast<const uint8_t*>(s), n);
  }
  void put(const uint8_t* d, size_t n) {
    if (len_ + n > cap_) {
      ok_ = false;
      return;
    }
    std::memcpy(p_ + len_, d, n);
    len_ += n;
  }
  bool ok() const { return ok_; }
  size_t len() const { return len_; }

 private:
  uint8_t* p_;
  size_t cap_;
  size_t len_ = 0;
  bool ok_ = true;
};

class In {
 public:
  In(const uint8_t* p, size_t len) : p_(p), len_(len) {}
  bool u8(uint8_t& v) { return get(&v, 1); }
  bool u16(uint16_t& v) {
    uint8_t b[2];
    if (!get(b, 2)) return false;
    v = proto::getU16(b);
    return true;
  }
  bool u32(uint32_t& v) {
    uint8_t b[4];
    if (!get(b, 4)) return false;
    v = proto::getU32(b);
    return true;
  }
  bool i64(int64_t& v) {
    uint32_t lo, hi;
    if (!u32(lo) || !u32(hi)) return false;
    v = static_cast<int64_t>((static_cast<uint64_t>(hi) << 32) | lo);
    return true;
  }
  bool str(char* out, size_t cap) {
    uint8_t n;
    if (!u8(n) || n + 1u > cap) return false;
    if (!get(reinterpret_cast<uint8_t*>(out), n)) return false;
    out[n] = '\0';
    return true;
  }
  bool get(uint8_t* d, size_t n) {
    if (pos_ + n > len_) return false;
    std::memcpy(d, p_ + pos_, n);
    pos_ += n;
    return true;
  }

 private:
  const uint8_t* p_;
  size_t len_;
  size_t pos_ = 0;
};

}  // namespace

size_t maxEncodedSize() {
  const size_t task = 1 + proto::kIdLength + 1 + proto::kMaxTitleBytes + 1 + 1 + 8 + 8 + 8;
  const size_t change = 4 + 1 + proto::kIdLength + 1 + 8 + 8;
  return 4 + 2 + 1 + 16 + 1 + proto::kIdLength + 4 + 1 + 2 + proto::kMaxTasks * task + 4 + 2 +
         proto::kMaxPendingChanges * change + 4;
}

size_t encode(const TodoState& s, uint8_t* out, size_t cap) {
  Out o(out, cap);
  o.put(reinterpret_cast<const uint8_t*>("RTD1"), 4);
  o.u16(kVersion);
  o.str(s.storeId, 16);
  o.str(s.syncId, proto::kIdLength);
  o.u32(s.revision);
  o.u8(s.hasSnapshot ? 1 : 0);
  o.u16(s.count);
  for (int i = 0; i < s.count; ++i) {
    const TodoTask& t = s.tasks[i];
    o.str(t.id, proto::kIdLength);
    o.str(t.title, proto::kMaxTitleBytes);
    o.u8(t.completed ? 1 : 0);
    o.u8(static_cast<uint8_t>(t.priority));
    o.i64(t.dueDate);
    o.i64(t.updatedAt);
    o.i64(t.editedAt);
  }
  o.u32(s.nextChangeSeq);
  o.u16(s.pendingCount);
  for (int i = 0; i < s.pendingCount; ++i) {
    const TodoChange& c = s.pending[i];
    o.u32(c.seq);
    o.str(c.id, proto::kIdLength);
    o.u8(c.completed ? 1 : 0);
    o.i64(c.changedAt);
    o.i64(c.baseEditedAt);
  }
  if (!o.ok()) return 0;
  const uint32_t crc = proto::crc32(out, o.len());
  o.u32(crc);
  return o.ok() ? o.len() : 0;
}

bool decode(const uint8_t* data, size_t len, TodoState& s) {
  if (!data || len < 10 || std::memcmp(data, "RTD1", 4) != 0) return false;
  const uint32_t crc = proto::getU32(data + len - 4);
  if (proto::crc32(data, len - 4) != crc) return false;
  In in(data + 4, len - 8);
  uint16_t version;
  if (!in.u16(version) || version != kVersion) return false;
  uint8_t b;
  uint16_t n;
  if (!in.str(s.storeId, sizeof(s.storeId)) || !in.str(s.syncId, sizeof(s.syncId)) || !in.u32(s.revision) ||
      !in.u8(b) || !in.u16(n) || n > proto::kMaxTasks)
    return false;
  s.hasSnapshot = b != 0;
  s.count = n;
  for (int i = 0; i < n; ++i) {
    TodoTask& t = s.tasks[i];
    uint8_t c, p;
    if (!in.str(t.id, sizeof(t.id)) || !in.str(t.title, sizeof(t.title)) || !in.u8(c) || !in.u8(p) ||
        !in.i64(t.dueDate) || !in.i64(t.updatedAt) || !in.i64(t.editedAt) || p > 2)
      return false;
    t.completed = c != 0;
    t.priority = static_cast<TaskPriority>(p);
  }
  if (!in.u32(s.nextChangeSeq) || !in.u16(n) || n > proto::kMaxPendingChanges) return false;
  s.pendingCount = n;
  for (int i = 0; i < n; ++i) {
    TodoChange& c = s.pending[i];
    uint8_t v;
    if (!in.u32(c.seq) || !in.str(c.id, sizeof(c.id)) || !in.u8(v) || !in.i64(c.changedAt) ||
        !in.i64(c.baseEditedAt))
      return false;
    c.completed = v != 0;
  }
  return true;
}

}  // namespace todocodec

bool MemoryFileStore::read(const char* name, uint8_t* buffer, size_t capacity, size_t& length) {
  static_cast<void>(name);
  if (!has_ || len_ > capacity) return false;
  std::memcpy(buffer, data_, len_);
  length = len_;
  return true;
}

bool MemoryFileStore::writeAtomic(const char* name, const uint8_t* data, size_t length) {
  static_cast<void>(name);
  ++writes_;
  if (failNext_) {
    failNext_ = false;
    return false;  // old content stays (atomic semantics)
  }
  if (length > kCapacity) return false;
  std::memcpy(data_, data, length);
  len_ = length;
  has_ = true;
  return true;
}

int MemoryFileStore::beginWriteAtomic(const char* name, const uint8_t* data, size_t length) {
  if (latency_ <= 0) return writeAtomic(name, data, length) ? 1 : 0;
  pendingData_ = data;
  pendingLen_ = length;
  pendingPolls_ = latency_;
  return -1;
}

int MemoryFileStore::pollWrite() {
  if (pendingPolls_ <= 0) return 1;
  if (--pendingPolls_ > 0) return -1;
  return writeAtomic(todocodec::kFileName, pendingData_, pendingLen_) ? 1 : 0;
}

}  // namespace re
