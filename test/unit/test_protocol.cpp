// Protocol building blocks: CRC, framing, JSON, task model and storage codec.
#include <cstring>
#include <memory>
#include <string>

#include "protocol/Crc32.h"
#include "protocol/FrameCodec.h"
#include "protocol/Json.h"
#include "sync/RobotLink.h"
#include "test_framework.h"
#include "todo/TodoModel.h"
#include "todo/TodoStorage.h"

using namespace re;
using namespace proto;

namespace {

std::string makeMessage(size_t n) {
  std::string s;
  for (size_t i = 0; i < n; ++i) s.push_back(static_cast<char>('a' + (i * 7) % 26));
  return s;
}

// Encodes msg and feeds all frames into the assembler; returns last result.
FeedResult roundTrip(const std::string& msg, size_t frameSize, FrameAssembler& as, int* frames = nullptr) {
  FrameEncoder enc;
  enc.begin(reinterpret_cast<const uint8_t*>(msg.data()), msg.size(), 7, frameSize);
  uint8_t f[kMaxFrameSize];
  FeedResult r = FeedResult::Ignored;
  int n = 0;
  while (size_t len = enc.next(f)) {
    CHECK(len <= clampFrameSize(frameSize));
    r = as.feed(f, len, 0);
    ++n;
  }
  if (frames) *frames = n;
  return r;
}

void fillTask(TodoTask& t, int i, bool done = false) {
  std::snprintf(t.id, sizeof(t.id), "00000000-0000-4000-8000-%012d", i);
  std::snprintf(t.title, sizeof(t.title), "Task %d", i);
  t.completed = done;
  t.priority = static_cast<TaskPriority>(i % 3);
  t.dueDate = 0;
  t.updatedAt = 1000 + i;
  t.editedAt = t.updatedAt;
}

}  // namespace

TEST_CASE("unit", crc32_matches_reference_vector) {
  const char* s = "123456789";
  CHECK(crc32(reinterpret_cast<const uint8_t*>(s), 9) == 0xCBF43926u);
  CHECK(crc32(nullptr, 0) == 0u);
  // incremental == one shot
  uint32_t c = crc32Update(0, reinterpret_cast<const uint8_t*>(s), 4);
  c = crc32Update(c, reinterpret_cast<const uint8_t*>(s) + 4, 5);
  CHECK(c == 0xCBF43926u);
}

TEST_CASE("unit", frames_round_trip_at_every_mtu) {
  static uint8_t buf[kMaxMessageSize];
  for (size_t frame : {size_t(20), size_t(23), size_t(100), size_t(182), size_t(244), size_t(500)}) {
    for (size_t len : {size_t(1), size_t(8), size_t(9), size_t(232), size_t(233), size_t(5000), kMaxMessageSize}) {
      FrameAssembler as(buf, sizeof(buf));
      std::string msg = makeMessage(len);
      int frames = 0;
      FeedResult r = roundTrip(msg, frame, as, &frames);
      CHECK_MSG(r == FeedResult::Complete, "frame %zu len %zu -> %s", frame, len, feedResultName(r));
      CHECK(as.length() == len);
      CHECK(std::memcmp(as.data(), msg.data(), len) == 0);
      CHECK(frames == FrameEncoder::framesFor(len, frame));
    }
  }
}

TEST_CASE("unit", frame_size_is_clamped_to_att_limits) {
  CHECK(clampFrameSize(0) == kMinFrameSize);
  CHECK(clampFrameSize(20) == 20);
  CHECK(clampFrameSize(512) == kMaxFrameSize);
}

TEST_CASE("unit", assembler_detects_gap_duplicate_and_resumes) {
  static uint8_t buf[4096];
  FrameAssembler as(buf, sizeof(buf));
  std::string msg = makeMessage(100);
  FrameEncoder enc;
  enc.begin(reinterpret_cast<const uint8_t*>(msg.data()), msg.size(), 3, 20);
  uint8_t f0[32], f1[32], f2[32];
  size_t n0 = enc.next(f0), n1 = enc.next(f1), n2 = enc.next(f2);
  CHECK(as.feed(f0, n0, 0) == FeedResult::Incomplete);
  CHECK(as.feed(f2, n2, 0) == FeedResult::Gap);  // frame 1 missing
  CHECK(as.expectedSeq() == 1);
  CHECK(as.feed(f1, n1, 0) == FeedResult::Incomplete);
  CHECK(as.feed(f1, n1, 0) == FeedResult::Duplicate);
  // resume from the requested sequence
  enc.seek(as.expectedSeq());
  FeedResult r = FeedResult::Ignored;
  uint8_t f[32];
  while (size_t n = enc.next(f)) r = as.feed(f, n, 0);
  CHECK(r == FeedResult::Complete);
  CHECK(std::memcmp(as.data(), msg.data(), msg.size()) == 0);
}

TEST_CASE("unit", assembler_rejects_bad_frames) {
  static uint8_t buf[256];
  FrameAssembler as(buf, sizeof(buf));
  // too large announced length
  std::string big = makeMessage(1000);
  CHECK(roundTrip(big, 20, as) != FeedResult::Complete);
  FrameEncoder enc;
  uint8_t f[32];
  enc.begin(reinterpret_cast<const uint8_t*>(big.data()), big.size(), 9, 20);
  size_t n = enc.next(f);
  CHECK(as.feed(f, n, 0) == FeedResult::TooLarge);
  // wrong magic / short frame / tx 0 are ignored
  uint8_t junk[8] = {0x00, 1, 0, 0, 1, 2, 3, 4};
  CHECK(as.feed(junk, sizeof(junk), 0) == FeedResult::Ignored);
  CHECK(as.feed(junk, 2, 0) == FeedResult::Ignored);
  uint8_t tx0[12] = {kFrameMagic, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0};
  CHECK(as.feed(tx0, sizeof(tx0), 0) == FeedResult::Ignored);
  // zero length
  uint8_t zero[12] = {kFrameMagic, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  CHECK(as.feed(zero, sizeof(zero), 0) == FeedResult::BadLength);
  // continuation frame without a start
  as.reset();
  uint8_t cont[8] = {kFrameMagic, 5, 1, 0, 'x', 'y', 'z', 'w'};
  CHECK(as.feed(cont, sizeof(cont), 0) == FeedResult::Ignored);
}

TEST_CASE("unit", assembler_detects_crc_error) {
  static uint8_t buf[1024];
  FrameAssembler as(buf, sizeof(buf));
  std::string msg = makeMessage(60);
  FrameEncoder enc;
  enc.begin(reinterpret_cast<const uint8_t*>(msg.data()), msg.size(), 4, 20);
  uint8_t f[32];
  FeedResult r = FeedResult::Ignored;
  int i = 0;
  while (size_t n = enc.next(f)) {
    if (i++ == 2) f[n - 1] ^= 0x40;
    r = as.feed(f, n, 0);
  }
  CHECK(r == FeedResult::BadCrc);
}

TEST_CASE("unit", assembler_times_out_incomplete_message) {
  static uint8_t buf[1024];
  FrameAssembler as(buf, sizeof(buf));
  std::string msg = makeMessage(60);
  FrameEncoder enc;
  enc.begin(reinterpret_cast<const uint8_t*>(msg.data()), msg.size(), 11, 20);
  uint8_t f[32];
  size_t n = enc.next(f);
  CHECK(as.feed(f, n, 1000) == FeedResult::Incomplete);
  uint8_t tx = 0;
  CHECK(!as.checkTimeout(1000 + kReassemblyTimeoutMs - 1, tx));
  CHECK(as.checkTimeout(1000 + kReassemblyTimeoutMs, tx));
  CHECK(tx == 11);
  CHECK(!as.active());
  // a new start frame always restarts cleanly
  enc.begin(reinterpret_cast<const uint8_t*>(msg.data()), msg.size(), 12, 20);
  FeedResult r = FeedResult::Ignored;
  while (size_t k = enc.next(f)) r = as.feed(f, k, 9000);
  CHECK(r == FeedResult::Complete);
}

TEST_CASE("unit", json_parses_and_reads_values) {
  const char* s = R"( {"type":"hello","v":1,"n":-42,"ok":true,"none":null,
      "arr":[1,"two",{"x":3}],"esc":"a\"b\\c\n\u00e4\ud83d\ude00","big":1797240000123} )";
  JsonView root = jsonParse(s, std::strlen(s));
  REQUIRE(root.valid());
  CHECK(root.type() == JsonType::Object);
  JsonView t;
  CHECK(root.get("type", t) && t.equals("hello"));
  int64_t v = 0;
  CHECK(root.getInt64("v", v) && v == 1);
  CHECK(root.getInt64("n", v) && v == -42);
  CHECK(root.getInt64("big", v) && v == 1797240000123LL);
  bool b = false;
  CHECK(root.getBool("ok", b) && b);
  bool isNull = false;
  CHECK(root.getNullableInt64("none", v, isNull) && isNull);
  CHECK(root.getNullableInt64("missing", v, isNull) && isNull);
  char out[64];
  CHECK(root.getString("esc", out, sizeof(out)));
  CHECK(std::strcmp(out, "a\"b\\c\n\xC3\xA4\xF0\x9F\x98\x80") == 0);
  JsonView arr;
  CHECK(root.get("arr", arr));
  JsonArrayIter it(arr);
  JsonView e;
  int count = 0;
  while (it.next(e)) ++count;
  CHECK(count == 3);
  // a string fills its buffer exactly (36-char UUID into 37 bytes)
  const char* idDoc = R"({"id":"3edaad80-ace2-497b-ab8b-9959133dda93"})";
  JsonView idv = jsonParse(idDoc, std::strlen(idDoc));
  char id[37];
  CHECK(idv.getString("id", id, sizeof(id)));
  char tooSmall[36];
  CHECK(!idv.getString("id", tooSmall, sizeof(tooSmall)));
  CHECK(!root.get("nope", t));
  CHECK(!root.getInt64("type", v));  // wrong type
}

TEST_CASE("unit", json_rejects_malformed_input) {
  const char* bad[] = {"",          "{",           "{\"a\":}",     "{\"a\":1,}",      "[1,2",     "{\"a\" 1}",
                       "tru",       "{\"a\":01}",  "\"ctl\x01\"",  "{\"a\":\"\\x\"}", "[1] x",    "{\"a\":1.}",
                       "{'a':1}",   "{\"a\":-}",   "nul"};
  for (const char* s : bad) CHECK_MSG(!jsonParse(s, std::strlen(s)).valid(), "accepted: %s", s);
  // nesting limit
  std::string deep(40, '[');
  deep += std::string(40, ']');
  CHECK(!jsonParse(deep.c_str(), deep.size(), 16).valid());
  // fractional numbers parse but are not integers
  JsonView f = jsonParse("1.5", 3);
  int64_t v;
  CHECK(f.valid() && !f.asInt64(v));
}

TEST_CASE("unit", json_writer_escapes_and_detects_overflow) {
  char buf[128];
  JsonWriter w(buf, sizeof(buf));
  w.beginObject().kv("t", "q\"\\\n\x01").kv("n", int64_t(-9007199254740991LL)).key("a").beginArray().num(1).null().boolean(
      false).endArray().endObject();
  CHECK(w.ok());
  static const char* const kExpected = R"({"t":"q\"\\\n\u0001","n":-9007199254740991,"a":[1,null,false]})";
  CHECK(std::strcmp(buf, kExpected) == 0);
  JsonView back = jsonParse(buf, w.length());
  CHECK(back.valid());
  char small[8];
  JsonWriter s(small, sizeof(small));
  s.beginObject().kv("long", "value").endObject();
  CHECK(!s.ok());
}

TEST_CASE("unit", task_ids_are_validated) {
  CHECK(isValidTaskId("3edaad80-ace2-497b-ab8b-9959133dda93"));
  CHECK(isValidTaskId("3EDAAD80-ACE2-497B-AB8B-9959133DDA93"));
  CHECK(!isValidTaskId("3edaad80-ace2-497b-ab8b-9959133dda9"));
  CHECK(!isValidTaskId("3edaad80xace2-497b-ab8b-9959133dda93"));
  CHECK(!isValidTaskId("zedaad80-ace2-497b-ab8b-9959133dda93"));
  CHECK(!isValidTaskId(nullptr));
}

TEST_CASE("unit", todo_toggle_queue_updates_and_acks) {
  auto s = std::make_unique<TodoState>();
  TodoTask t;
  fillTask(t, 1);
  s->upsert(t);
  CHECK(s->recordToggle(t.id, 5000));
  CHECK(s->pendingCount == 1);
  CHECK(s->tasks[0].completed);
  CHECK(s->pending[0].baseEditedAt == t.editedAt);
  const uint32_t firstSeq = s->pending[0].seq;
  // toggling back updates the same entry with a new seq (never cancelled:
  // the first value may already be on its way to the phone)
  CHECK(s->recordToggle(t.id, 6000));
  CHECK(s->pendingCount == 1);
  CHECK(!s->tasks[0].completed);
  CHECK(!s->pending[0].completed);
  CHECK(s->pending[0].seq > firstSeq);
  CHECK(s->ackPending(firstSeq) == 0);  // ack of the old seq keeps the newer value
  CHECK(s->pendingCount == 1);
  CHECK(s->recordToggle(t.id, 7000));
  uint32_t seq = s->pending[0].seq;
  CHECK(s->ackPending(seq - 1) == 0);
  CHECK(s->ackPending(seq) == 1);
  CHECK(s->pendingCount == 0);
  CHECK(!s->recordToggle("00000000-0000-4000-8000-999999999999", 1));
}

TEST_CASE("unit", todo_overlay_keeps_pending_change_only_on_same_base) {
  auto s = std::make_unique<TodoState>();
  TodoTask a, b;
  fillTask(a, 1);
  fillTask(b, 2);
  s->upsert(a);
  s->upsert(b);
  s->recordToggle(a.id, 1);
  s->recordToggle(b.id, 1);
  // new data from the phone: a unchanged, b edited on the phone
  TodoTask a2 = a, b2 = b;
  b2.updatedAt += 100;
  b2.editedAt = b2.updatedAt;  // edited on the phone
  s->upsert(a2);
  s->upsert(b2);
  s->overlayPending();
  CHECK(s->tasks[s->find(a.id)].completed);   // still shows the robot's toggle
  CHECK(!s->tasks[s->find(b.id)].completed);  // phone's newer value wins on screen
}

TEST_CASE("unit", todo_display_order_is_deterministic) {
  auto s = std::make_unique<TodoState>();
  TodoTask t;
  fillTask(t, 1);  // normal
  t.priority = TaskPriority::Normal;
  s->upsert(t);
  fillTask(t, 2, true);  // completed
  s->upsert(t);
  fillTask(t, 3);
  t.priority = TaskPriority::High;
  s->upsert(t);
  fillTask(t, 4);
  t.priority = TaskPriority::Normal;
  t.dueDate = 5;
  s->upsert(t);
  uint8_t order[proto::kMaxTasks];
  int n = sortForDisplay(*s, order, proto::kMaxTasks);
  REQUIRE(n == 4);
  CHECK(std::strstr(s->tasks[order[0]].title, "3"));  // high first
  CHECK(std::strstr(s->tasks[order[1]].title, "4"));  // due date before none
  CHECK(std::strstr(s->tasks[order[2]].title, "1"));
  CHECK(std::strstr(s->tasks[order[3]].title, "2"));  // completed last
}

TEST_CASE("unit", todo_storage_round_trips_and_detects_corruption) {
  auto s = std::make_unique<TodoState>();
  std::strcpy(s->storeId, "0123456789abcdef");
  std::strcpy(s->syncId, "3edaad80-ace2-497b-ab8b-9959133dda93");
  s->revision = 77;
  s->hasSnapshot = true;
  for (int i = 0; i < proto::kMaxTasks; ++i) {
    TodoTask t;
    fillTask(t, i, i % 4 == 0);
    std::memset(t.title, 'x', proto::kMaxTitleBytes);  // worst case title
    t.title[proto::kMaxTitleBytes] = '\0';
    t.dueDate = i * 1000LL;
    s->upsert(t);
  }
  for (int i = 0; i < proto::kMaxPendingChanges; ++i) s->recordToggle(s->tasks[i].id, 99);
  static uint8_t buf[32 * 1024];
  CHECK(todocodec::maxEncodedSize() <= sizeof(RobotLinkMemory::scratch));
  size_t n = todocodec::encode(*s, buf, sizeof(buf));
  REQUIRE(n > 0);
  CHECK(n <= todocodec::maxEncodedSize());
  auto back = std::make_unique<TodoState>();
  CHECK(todocodec::decode(buf, n, *back));
  CHECK(back->count == s->count);
  CHECK(back->revision == 77);
  CHECK(back->pendingCount == s->pendingCount);
  CHECK(std::strcmp(back->tasks[42].title, s->tasks[42].title) == 0);
  CHECK(back->tasks[42].dueDate == 42000);
  buf[n / 2] ^= 1;
  CHECK(!todocodec::decode(buf, n, *back));
  CHECK(!todocodec::decode(buf, 5, *back));
  CHECK(todocodec::encode(*s, buf, 100) == 0);  // does not fit -> 0, never partial
}

TEST_CASE("unit", memory_store_write_failure_keeps_old_content) {
  static MemoryFileStore store;
  const uint8_t a[3] = {1, 2, 3}, b[2] = {9, 9};
  CHECK(store.writeAtomic("x", a, 3));
  store.failNextWrite();
  CHECK(!store.writeAtomic("x", b, 2));
  uint8_t out[8];
  size_t len = 0;
  CHECK(store.read("x", out, sizeof(out), len));
  CHECK(len == 3 && out[2] == 3);
}
