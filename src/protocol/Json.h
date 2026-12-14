// Minimal, allocation-free JSON reader and writer for the BLE protocol.
// The reader validates the whole document once (strict RFC 8259 syntax,
// nesting limit) and then hands out views into the original buffer.
#pragma once

#include <cstddef>
#include <cstdint>

namespace proto {

enum class JsonType : uint8_t { Invalid, Null, Bool, Number, String, Array, Object };

class JsonView {
 public:
  JsonView() = default;
  JsonView(const char* begin, const char* end, JsonType type) : b_(begin), e_(end), t_(type) {}

  JsonType type() const { return t_; }
  bool valid() const { return t_ != JsonType::Invalid; }
  bool isNull() const { return t_ == JsonType::Null; }

  // Object member lookup (first match). Returns false if missing / not an object.
  bool get(const char* key, JsonView& out) const;
  // Typed accessors; return false on type mismatch.
  bool asBool(bool& out) const;
  bool asInt64(int64_t& out) const;  // integers only (no fraction/exponent)
  // Unescapes into out (UTF-8, NUL-terminated). Fails if it does not fit.
  bool asString(char* out, size_t cap, size_t* outLen = nullptr) const;
  // Compare a string value with a literal (after unescaping).
  bool equals(const char* literal) const;

  // Convenience: member as typed value.
  bool getString(const char* key, char* out, size_t cap, size_t* outLen = nullptr) const;
  bool getInt64(const char* key, int64_t& out) const;
  bool getBool(const char* key, bool& out) const;
  // Member that may be null: sets isNull accordingly.
  bool getNullableInt64(const char* key, int64_t& out, bool& isNull) const;

  const char* begin() const { return b_; }
  const char* end() const { return e_; }

 private:
  const char* b_ = nullptr;
  const char* e_ = nullptr;
  JsonType t_ = JsonType::Invalid;
};

// Iterates the elements of an array view.
class JsonArrayIter {
 public:
  explicit JsonArrayIter(const JsonView& array);
  bool next(JsonView& out);
  int index() const { return idx_; }

 private:
  const char* p_ = nullptr;
  const char* e_ = nullptr;
  int idx_ = -1;
  bool done_ = true;
};

// Parses and validates a complete document. Returns an invalid view on error.
JsonView jsonParse(const char* text, size_t len, int maxDepth = 16);

// Writes JSON into a fixed buffer. All writes after an overflow are ignored
// and ok() becomes false.
class JsonWriter {
 public:
  JsonWriter(char* buffer, size_t capacity);

  JsonWriter& beginObject();
  JsonWriter& endObject();
  JsonWriter& beginArray();
  JsonWriter& endArray();
  JsonWriter& key(const char* k);
  JsonWriter& str(const char* s);
  JsonWriter& num(int64_t v);
  JsonWriter& boolean(bool v);
  JsonWriter& null();
  // Inserts an already serialized JSON value.
  JsonWriter& rawJson(const char* json, size_t n) {
    sep();
    raw(json, n);
    return *this;
  }
  // key + value shortcuts
  JsonWriter& kv(const char* k, const char* s) { return key(k).str(s); }
  JsonWriter& kv(const char* k, int64_t v) { return key(k).num(v); }
  JsonWriter& kvb(const char* k, bool v) { return key(k).boolean(v); }

  bool ok() const { return ok_; }
  size_t length() const { return len_; }
  const char* c_str() const { return buf_; }

 private:
  void raw(const char* s, size_t n);
  void rawc(char c) { raw(&c, 1); }
  void sep();

  char* buf_;
  size_t cap_;
  size_t len_ = 0;
  bool ok_ = true;
  int depth_ = 0;
  bool first_[16] = {};
  bool afterKey_ = false;
};

}  // namespace proto
