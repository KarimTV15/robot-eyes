// DualSlotStore: power-loss safe A/B storage used by the ESP32 (LittleFS).
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "test_framework.h"
#include "todo/DualSlotStore.h"
#include "todo/TodoModel.h"
#include "todo/TodoStorage.h"

using namespace re;

namespace {

// In-memory raw files with fault injection.
class FakeRawFiles : public IRawFiles {
 public:
  std::map<std::string, std::vector<uint8_t>> files;
  int tornWriteBytes = -1;  // >= 0: next write stores only this many bytes and "loses power"
  bool failNext = false;
  int writes = 0;

  bool readFile(const char* path, uint8_t* buffer, size_t capacity, size_t& length) override {
    auto it = files.find(path);
    if (it == files.end() || it->second.size() > capacity) return false;
    std::memcpy(buffer, it->second.data(), it->second.size());
    length = it->second.size();
    return true;
  }
  bool writeFile(const char* path, const uint8_t* data, size_t length) override {
    ++writes;
    if (failNext) {
      failNext = false;
      return false;
    }
    if (tornWriteBytes >= 0) {
      size_t n = static_cast<size_t>(tornWriteBytes) < length ? static_cast<size_t>(tornWriteBytes) : length;
      files[path].assign(data, data + n);
      tornWriteBytes = -1;
      return false;
    }
    files[path].assign(data, data + length);
    return true;
  }
};

uint8_t gScratch[DualSlotStore::kHeaderSize + 32 * 1024];

std::string readString(DualSlotStore& s) {
  uint8_t buf[256];
  size_t n = 0;
  if (!s.read("todo.bin", buf, sizeof(buf), n)) return "<none>";
  return std::string(reinterpret_cast<char*>(buf), n);
}

bool writeString(DualSlotStore& s, const char* text) {
  return s.writeAtomic("todo.bin", reinterpret_cast<const uint8_t*>(text), std::strlen(text));
}

}  // namespace

TEST_CASE("unit", dual_slot_store_alternates_and_reads_newest) {
  FakeRawFiles fs;
  DualSlotStore s(fs, "/todo", gScratch, sizeof(gScratch));
  CHECK(readString(s) == "<none>");
  CHECK(writeString(s, "one"));
  CHECK(readString(s) == "one");
  CHECK(writeString(s, "two"));
  CHECK(readString(s) == "two");
  CHECK(writeString(s, "three"));
  CHECK(readString(s) == "three");
  CHECK(fs.files.size() == 2);  // exactly two slots
  CHECK(fs.files.count("/todo/todo.bin.a") == 1);
  CHECK(fs.files.count("/todo/todo.bin.b") == 1);
}

TEST_CASE("unit", dual_slot_store_survives_torn_write_at_every_byte) {
  // Power loss at any byte of the new slot must leave the previous content.
  const char* oldText = "previous valid snapshot";
  const char* newText = "the new snapshot that was being written";
  const size_t total = DualSlotStore::kHeaderSize + std::strlen(newText);
  for (size_t cut = 0; cut < total; ++cut) {
    FakeRawFiles fs;
    DualSlotStore s(fs, "/todo", gScratch, sizeof(gScratch));
    CHECK(writeString(s, "older"));
    CHECK(writeString(s, oldText));
    fs.tornWriteBytes = static_cast<int>(cut);
    CHECK(!writeString(s, newText));
    CHECK_MSG(readString(s) == oldText, "cut at byte %u", static_cast<unsigned>(cut));
    // The next write works again and wins.
    CHECK(writeString(s, newText));
    CHECK(readString(s) == newText);
  }
}

TEST_CASE("unit", dual_slot_store_ignores_corrupt_slot_and_failed_write) {
  FakeRawFiles fs;
  DualSlotStore s(fs, "/todo", gScratch, sizeof(gScratch));
  CHECK(writeString(s, "alpha"));
  CHECK(writeString(s, "beta"));
  // Flip a payload bit in the newest slot (bit rot) -> fall back to the other.
  auto& b = fs.files["/todo/todo.bin.b"];
  b[DualSlotStore::kHeaderSize] ^= 0x01;
  CHECK(readString(s) == "alpha");
  // A write that reports failure never replaces the valid content.
  fs.failNext = true;
  CHECK(!writeString(s, "gamma"));
  CHECK(readString(s) == "alpha");
  // Both slots broken -> nothing (the robot then starts empty, never crashes).
  fs.files["/todo/todo.bin.a"].resize(3);
  b.clear();
  CHECK(readString(s) == "<none>");
  CHECK(writeString(s, "fresh"));
  CHECK(readString(s) == "fresh");
}

TEST_CASE("unit", dual_slot_store_round_trips_a_full_todo_state) {
  static TodoState st;
  static TodoState back;
  st.reset();
  std::strcpy(st.storeId, "0123456789abcdef");
  st.hasSnapshot = true;
  st.revision = 7;
  for (int i = 0; i < 100; ++i) {
    TodoTask t{};
    std::snprintf(t.id, sizeof(t.id), "00000000-0000-4000-8000-%012d", i);
    std::snprintf(t.title, sizeof(t.title), "Aufgabe %d \xC3\xA4\xC3\xB6\xC3\xBC \xF0\x9F\x98\x80 %s", i,
                  "with a fairly long title to fill the record up to the limit of 120 bytes...");
    t.updatedAt = 1797240000000LL + i;
    t.editedAt = t.updatedAt;
    CHECK(st.upsert(t));
  }
  static uint8_t enc[32 * 1024];
  const size_t n = todocodec::encode(st, enc, sizeof(enc));
  CHECK(n > 0);
  FakeRawFiles fs;
  DualSlotStore s(fs, "/todo", gScratch, sizeof(gScratch));
  CHECK(s.writeAtomic(todocodec::kFileName, enc, n));
  static uint8_t dec[32 * 1024];
  size_t m = 0;
  CHECK(s.read(todocodec::kFileName, dec, sizeof(dec), m));
  CHECK(m == n);
  CHECK(todocodec::decode(dec, m, back));
  CHECK(back.count == 100);
  CHECK(std::strcmp(back.tasks[42].title, st.tasks[42].title) == 0);
}
