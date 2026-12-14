#include "Json.h"

#include <cstring>

namespace proto {

namespace {

inline bool isWs(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

const char* skipWs(const char* p, const char* e) {
  while (p < e && isWs(*p)) ++p;
  return p;
}

int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// Scans a string starting at the opening quote. Returns pointer after the
// closing quote, or nullptr if malformed.
const char* scanString(const char* p, const char* e) {
  if (p >= e || *p != '"') return nullptr;
  ++p;
  while (p < e) {
    unsigned char c = static_cast<unsigned char>(*p);
    if (c == '"') return p + 1;
    if (c < 0x20) return nullptr;  // control characters must be escaped
    if (c == '\\') {
      ++p;
      if (p >= e) return nullptr;
      switch (*p) {
        case '"': case '\\': case '/': case 'b': case 'f': case 'n': case 'r': case 't': ++p; break;
        case 'u':
          if (e - p < 5) return nullptr;
          for (int i = 1; i <= 4; ++i)
            if (hexVal(p[i]) < 0) return nullptr;
          p += 5;
          break;
        default: return nullptr;
      }
    } else {
      ++p;
    }
  }
  return nullptr;
}

const char* scanNumber(const char* p, const char* e) {
  const char* s = p;
  if (p < e && *p == '-') ++p;
  if (p >= e) return nullptr;
  if (*p == '0') {
    ++p;
  } else if (*p >= '1' && *p <= '9') {
    while (p < e && *p >= '0' && *p <= '9') ++p;
  } else {
    return nullptr;
  }
  if (p < e && *p == '.') {
    ++p;
    if (p >= e || *p < '0' || *p > '9') return nullptr;
    while (p < e && *p >= '0' && *p <= '9') ++p;
  }
  if (p < e && (*p == 'e' || *p == 'E')) {
    ++p;
    if (p < e && (*p == '+' || *p == '-')) ++p;
    if (p >= e || *p < '0' || *p > '9') return nullptr;
    while (p < e && *p >= '0' && *p <= '9') ++p;
  }
  return p > s ? p : nullptr;
}

bool matchLit(const char* p, const char* e, const char* lit) {
  size_t n = std::strlen(lit);
  return static_cast<size_t>(e - p) >= n && std::memcmp(p, lit, n) == 0;
}

// Validating scan of any value. Returns end pointer or nullptr.
const char* scanValue(const char* p, const char* e, int depth, JsonType* type) {
  p = skipWs(p, e);
  if (p >= e) return nullptr;
  switch (*p) {
    case '"':
      if (type) *type = JsonType::String;
      return scanString(p, e);
    case 't':
      if (type) *type = JsonType::Bool;
      return matchLit(p, e, "true") ? p + 4 : nullptr;
    case 'f':
      if (type) *type = JsonType::Bool;
      return matchLit(p, e, "false") ? p + 5 : nullptr;
    case 'n':
      if (type) *type = JsonType::Null;
      return matchLit(p, e, "null") ? p + 4 : nullptr;
    case '{': {
      if (depth <= 0) return nullptr;
      if (type) *type = JsonType::Object;
      p = skipWs(p + 1, e);
      if (p < e && *p == '}') return p + 1;
      while (true) {
        p = skipWs(p, e);
        p = scanString(p, e);
        if (!p) return nullptr;
        p = skipWs(p, e);
        if (p >= e || *p != ':') return nullptr;
        p = scanValue(p + 1, e, depth - 1, nullptr);
        if (!p) return nullptr;
        p = skipWs(p, e);
        if (p >= e) return nullptr;
        if (*p == ',') {
          ++p;
          continue;
        }
        if (*p == '}') return p + 1;
        return nullptr;
      }
    }
    case '[': {
      if (depth <= 0) return nullptr;
      if (type) *type = JsonType::Array;
      p = skipWs(p + 1, e);
      if (p < e && *p == ']') return p + 1;
      while (true) {
        p = scanValue(p, e, depth - 1, nullptr);
        if (!p) return nullptr;
        p = skipWs(p, e);
        if (p >= e) return nullptr;
        if (*p == ',') {
          ++p;
          continue;
        }
        if (*p == ']') return p + 1;
        return nullptr;
      }
    }
    default:
      if (type) *type = JsonType::Number;
      return scanNumber(p, e);
  }
}

// Fast scan of an already validated value.
const char* skipValue(const char* p, const char* e, JsonType* type) { return scanValue(p, e, 64, type); }

void putUtf8(char* out, size_t& n, uint32_t cp) {
  if (cp < 0x80) {
    out[n++] = static_cast<char>(cp);
  } else if (cp < 0x800) {
    out[n++] = static_cast<char>(0xC0 | (cp >> 6));
    out[n++] = static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out[n++] = static_cast<char>(0xE0 | (cp >> 12));
    out[n++] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out[n++] = static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    out[n++] = static_cast<char>(0xF0 | (cp >> 18));
    out[n++] = static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    out[n++] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out[n++] = static_cast<char>(0x80 | (cp & 0x3F));
  }
}

}  // namespace

JsonView jsonParse(const char* text, size_t len, int maxDepth) {
  if (!text) return {};
  const char* e = text + len;
  JsonType t = JsonType::Invalid;
  const char* b = skipWs(text, e);
  const char* end = scanValue(b, e, maxDepth, &t);
  if (!end) return {};
  if (skipWs(end, e) != e) return {};
  return JsonView(b, end, t);
}

bool JsonView::get(const char* key, JsonView& out) const {
  if (t_ != JsonType::Object) return false;
  const char* p = skipWs(b_ + 1, e_);
  if (p < e_ && *p == '}') return false;
  while (p < e_) {
    p = skipWs(p, e_);
    const char* ks = p;
    const char* ke = scanString(p, e_);
    if (!ke) return false;
    JsonView k(ks, ke, JsonType::String);
    p = skipWs(ke, e_);
    ++p;  // ':'
    p = skipWs(p, e_);
    JsonType vt = JsonType::Invalid;
    const char* ve = skipValue(p, e_, &vt);
    if (!ve) return false;
    if (k.equals(key)) {
      out = JsonView(p, ve, vt);
      return true;
    }
    p = skipWs(ve, e_);
    if (p < e_ && *p == ',') ++p;
    else break;
  }
  return false;
}

bool JsonView::asBool(bool& out) const {
  if (t_ != JsonType::Bool) return false;
  out = *b_ == 't';
  return true;
}

bool JsonView::asInt64(int64_t& out) const {
  if (t_ != JsonType::Number) return false;
  const char* p = b_;
  bool neg = false;
  if (*p == '-') {
    neg = true;
    ++p;
  }
  int64_t v = 0;
  int digits = 0;
  while (p < e_ && *p >= '0' && *p <= '9') {
    if (++digits > 18) return false;  // keep within int64 range
    v = v * 10 + (*p - '0');
    ++p;
  }
  if (p != e_ || digits == 0) return false;  // fraction or exponent
  out = neg ? -v : v;
  return true;
}

bool JsonView::asString(char* out, size_t cap, size_t* outLen) const {
  if (t_ != JsonType::String || !out || cap == 0) return false;
  size_t n = 0;
  const char* p = b_ + 1;
  const char* e = e_ - 1;  // closing quote
  while (p < e) {
    char c = *p++;
    if (c != '\\') {
      if (n + 1 >= cap) return false;  // room for the byte + NUL
      out[n++] = c;
      continue;
    }
    char esc = *p++;
    if (n + (esc == 'u' ? 4 : 1) >= cap) return false;  // a \u escape can produce 4 bytes
    switch (esc) {
      case '"': out[n++] = '"'; break;
      case '\\': out[n++] = '\\'; break;
      case '/': out[n++] = '/'; break;
      case 'b': out[n++] = '\b'; break;
      case 'f': out[n++] = '\f'; break;
      case 'n': out[n++] = '\n'; break;
      case 'r': out[n++] = '\r'; break;
      case 't': out[n++] = '\t'; break;
      case 'u': {
        uint32_t cp = 0;
        for (int i = 0; i < 4; ++i) cp = (cp << 4) | static_cast<uint32_t>(hexVal(p[i]));
        p += 4;
        if (cp >= 0xD800 && cp <= 0xDBFF) {
          // high surrogate: expect \uDC00..\uDFFF
          if (e - p >= 6 && p[0] == '\\' && p[1] == 'u') {
            uint32_t lo = 0;
            bool okHex = true;
            for (int i = 0; i < 4; ++i) {
              int h = hexVal(p[2 + i]);
              if (h < 0) okHex = false;
              lo = (lo << 4) | static_cast<uint32_t>(h < 0 ? 0 : h);
            }
            if (okHex && lo >= 0xDC00 && lo <= 0xDFFF) {
              p += 6;
              cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
            } else {
              cp = 0xFFFD;
            }
          } else {
            cp = 0xFFFD;
          }
        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
          cp = 0xFFFD;
        }
        if (cp == 0) cp = 0xFFFD;  // no embedded NULs
        putUtf8(out, n, cp);
        break;
      }
      default: return false;
    }
  }
  out[n] = '\0';
  if (outLen) *outLen = n;
  return true;
}

bool JsonView::equals(const char* literal) const {
  if (t_ != JsonType::String || !literal) return false;
  // Fast path: no escapes in the raw string.
  const size_t rawLen = static_cast<size_t>(e_ - b_ - 2);
  if (!std::memchr(b_ + 1, '\\', rawLen)) return std::strlen(literal) == rawLen && std::memcmp(b_ + 1, literal, rawLen) == 0;
  char tmp[128];
  if (!asString(tmp, sizeof(tmp))) return false;
  return std::strcmp(tmp, literal) == 0;
}

bool JsonView::getString(const char* key, char* out, size_t cap, size_t* outLen) const {
  JsonView v;
  return get(key, v) && v.asString(out, cap, outLen);
}
bool JsonView::getInt64(const char* key, int64_t& out) const {
  JsonView v;
  return get(key, v) && v.asInt64(out);
}
bool JsonView::getBool(const char* key, bool& out) const {
  JsonView v;
  return get(key, v) && v.asBool(out);
}
bool JsonView::getNullableInt64(const char* key, int64_t& out, bool& isNull) const {
  JsonView v;
  if (!get(key, v)) {
    isNull = true;
    out = 0;
    return true;  // missing == null
  }
  if (v.isNull()) {
    isNull = true;
    out = 0;
    return true;
  }
  isNull = false;
  return v.asInt64(out);
}

JsonArrayIter::JsonArrayIter(const JsonView& array) {
  if (array.type() != JsonType::Array) return;
  p_ = skipWs(array.begin() + 1, array.end());
  e_ = array.end();
  done_ = p_ >= e_ || *p_ == ']';
}

bool JsonArrayIter::next(JsonView& out) {
  if (done_) return false;
  p_ = skipWs(p_, e_);
  JsonType t = JsonType::Invalid;
  const char* ve = skipValue(p_, e_, &t);
  if (!ve) {
    done_ = true;
    return false;
  }
  out = JsonView(p_, ve, t);
  ++idx_;
  p_ = skipWs(ve, e_);
  if (p_ < e_ && *p_ == ',') ++p_;
  else done_ = true;
  return true;
}

// ------------------------------------------------------------------ writer --
JsonWriter::JsonWriter(char* buffer, size_t capacity) : buf_(buffer), cap_(capacity) {
  if (buf_ && cap_) buf_[0] = '\0';
  else ok_ = false;
}

void JsonWriter::raw(const char* s, size_t n) {
  if (!ok_) return;
  if (len_ + n + 1 > cap_) {
    ok_ = false;
    return;
  }
  std::memcpy(buf_ + len_, s, n);
  len_ += n;
  buf_[len_] = '\0';
}

void JsonWriter::sep() {
  if (afterKey_) {
    afterKey_ = false;
    return;
  }
  if (depth_ > 0) {
    if (!first_[depth_]) rawc(',');
    first_[depth_] = false;
  }
}

JsonWriter& JsonWriter::beginObject() {
  sep();
  rawc('{');
  if (depth_ < 15) first_[++depth_] = true;
  else ok_ = false;
  return *this;
}
JsonWriter& JsonWriter::endObject() {
  rawc('}');
  if (depth_ > 0) --depth_;
  return *this;
}
JsonWriter& JsonWriter::beginArray() {
  sep();
  rawc('[');
  if (depth_ < 15) first_[++depth_] = true;
  else ok_ = false;
  return *this;
}
JsonWriter& JsonWriter::endArray() {
  rawc(']');
  if (depth_ > 0) --depth_;
  return *this;
}
JsonWriter& JsonWriter::key(const char* k) {
  str(k);
  rawc(':');
  afterKey_ = true;
  return *this;
}
JsonWriter& JsonWriter::str(const char* s) {
  sep();
  rawc('"');
  static const char hex[] = "0123456789abcdef";
  for (const char* p = s ? s : ""; *p; ++p) {
    unsigned char c = static_cast<unsigned char>(*p);
    switch (c) {
      case '"': raw("\\\"", 2); break;
      case '\\': raw("\\\\", 2); break;
      case '\n': raw("\\n", 2); break;
      case '\r': raw("\\r", 2); break;
      case '\t': raw("\\t", 2); break;
      default:
        if (c < 0x20) {
          char u[6] = {'\\', 'u', '0', '0', hex[c >> 4], hex[c & 15]};
          raw(u, 6);
        } else {
          rawc(static_cast<char>(c));
        }
    }
  }
  rawc('"');
  return *this;
}
JsonWriter& JsonWriter::num(int64_t v) {
  sep();
  char tmp[24];
  int n = 0;
  bool neg = v < 0;
  uint64_t u = neg ? static_cast<uint64_t>(-(v + 1)) + 1 : static_cast<uint64_t>(v);
  do {
    tmp[n++] = static_cast<char>('0' + u % 10);
    u /= 10;
  } while (u);
  if (neg) tmp[n++] = '-';
  char out[24];
  for (int i = 0; i < n; ++i) out[i] = tmp[n - 1 - i];
  raw(out, static_cast<size_t>(n));
  return *this;
}
JsonWriter& JsonWriter::boolean(bool v) {
  sep();
  if (v) raw("true", 4);
  else raw("false", 5);
  return *this;
}
JsonWriter& JsonWriter::null() {
  sep();
  raw("null", 4);
  return *this;
}

}  // namespace proto
