#include "Font.h"

#include <cstring>

#include "fonts/FontDigits.h"
#include "fonts/FontHeading.h"
#include "fonts/FontSmall.h"
#include "fonts/FontTitle.h"

namespace re {

uint32_t utf8Next(const char*& p, const char* end) {
  const auto* s = reinterpret_cast<const unsigned char*>(p);
  const auto* e = reinterpret_cast<const unsigned char*>(end);
  if (s >= e) return 0;
  uint32_t c = *s++;
  int extra = 0;
  if (c < 0x80) {
    extra = 0;
  } else if ((c & 0xE0) == 0xC0) {
    c &= 0x1F;
    extra = 1;
  } else if ((c & 0xF0) == 0xE0) {
    c &= 0x0F;
    extra = 2;
  } else if ((c & 0xF8) == 0xF0) {
    c &= 0x07;
    extra = 3;
  } else {
    p = reinterpret_cast<const char*>(s);
    return 0xFFFD;
  }
  for (int i = 0; i < extra; ++i) {
    if (s >= e || (*s & 0xC0) != 0x80) {
      p = reinterpret_cast<const char*>(s);
      return 0xFFFD;
    }
    c = (c << 6) | (*s++ & 0x3F);
  }
  p = reinterpret_cast<const char*>(s);
  return c;
}

const GlyphInfo& Font::glyph(uint32_t cp) const {
  int lo = 0, hi = static_cast<int>(d_.glyphCount) - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    uint32_t v = d_.glyphs[mid].codepoint;
    if (v == cp) return d_.glyphs[mid];
    if (v < cp) lo = mid + 1;
    else hi = mid - 1;
  }
  // Typographic quotes etc. that are missing fall back to ASCII look-alikes.
  if (cp == 0x00A0) return glyph(' ');
  return d_.glyphs[d_.fallbackIndex];
}

int Font::measureN(const char* text, size_t len, int tracking) const {
  if (!text) return 0;
  const char* p = text;
  const char* end = text + len;
  int w = 0;
  bool first = true;
  while (p < end && *p) {
    uint32_t cp = utf8Next(p, end);
    if (!first) w += tracking;
    w += glyph(cp).advance;
    first = false;
  }
  return w;
}

int Font::measure(const char* text, int tracking) const {
  return text ? measureN(text, std::strlen(text), tracking) : 0;
}

int Font::drawN(Canvas& c, int x, int baselineY, const char* text, size_t len, Color color, uint8_t alpha,
                const Rect& clipIn, int tracking) const {
  if (!text || alpha == 0) return x;
  const Rect clip = Rect::intersect(clipIn, c.bounds());
  if (clip.empty()) return x + measureN(text, len, tracking);
  uint16_t* px = c.data();
  const int stride = c.width();
  const int cr = toByte(color.r), cg = toByte(color.g), cb = toByte(color.b);  // Color is 0..1
  const char* p = text;
  const char* end = text + len;
  bool first = true;
  while (p < end && *p) {
    uint32_t cp = utf8Next(p, end);
    if (!first) x += tracking;
    first = false;
    const GlyphInfo& g = glyph(cp);
    const int gx = x + g.xOff;
    const int gy = baselineY - g.yOff;
    if (g.w > 0 && gx < clip.x1 && gx + g.w > clip.x0 && gy < clip.y1 && gy + g.h > clip.y0) {
      const uint8_t* bm = d_.bitmap + g.offset;
      for (int row = 0; row < g.h; ++row) {
        const int yy = gy + row;
        if (yy < clip.y0 || yy >= clip.y1) continue;
        for (int col = 0; col < g.w; ++col) {
          const int xx = gx + col;
          if (xx < clip.x0 || xx >= clip.x1) continue;
          const int idx = row * g.w + col;
          const uint8_t byte = bm[idx >> 1];
          const int a4 = (idx & 1) ? (byte & 0x0F) : (byte >> 4);
          if (a4 == 0) continue;
          const int a = (a4 * 17 * alpha + 127) / 255;  // 0..255
          uint16_t& d = px[yy * stride + xx];
          uint8_t dr, dg, db;
          unpackRGB565(d, dr, dg, db);
          d = packRGB565(static_cast<uint8_t>(dr + ((cr - dr) * a) / 255),
                         static_cast<uint8_t>(dg + ((cg - dg) * a) / 255),
                         static_cast<uint8_t>(db + ((cb - db) * a) / 255));
        }
      }
    }
    x += g.advance;
  }
  return x;
}

int Font::draw(Canvas& c, int x, int baselineY, const char* text, Color color, uint8_t alpha, const Rect& clip,
               int tracking) const {
  return text ? drawN(c, x, baselineY, text, std::strlen(text), color, alpha, clip, tracking) : x;
}

bool Font::ellipsize(const char* text, int maxWidth, char* out, size_t outCap) const {
  if (!out || outCap == 0) return false;
  out[0] = '\0';
  if (!text) return false;
  const size_t len = std::strlen(text);
  if (measureN(text, len) <= maxWidth) {
    size_t n = len < outCap - 1 ? len : outCap - 1;
    std::memcpy(out, text, n);
    out[n] = '\0';
    return n < len;
  }
  static const char kEllipsis[] = "\xE2\x80\xA6";  // U+2026
  const int ellW = glyph(0x2026).advance;
  const char* p = text;
  const char* end = text + len;
  int w = 0;
  const char* cut = text;
  while (p < end) {
    const char* before = p;
    uint32_t cp = utf8Next(p, end);
    int adv = glyph(cp).advance;
    if (w + adv + ellW > maxWidth) break;
    w += adv;
    cut = p;
    static_cast<void>(before);
  }
  // Do not end with a space before the ellipsis.
  while (cut > text && cut[-1] == ' ') --cut;
  size_t n = static_cast<size_t>(cut - text);
  if (n + sizeof(kEllipsis) > outCap) n = outCap > sizeof(kEllipsis) ? outCap - sizeof(kEllipsis) : 0;
  std::memcpy(out, text, n);
  std::memcpy(out + n, kEllipsis, sizeof(kEllipsis));  // includes '\0'
  return true;
}

const Font& fontTitle() {
  static const Font f(fontdata::kTitle);
  return f;
}
const Font& fontSmall() {
  static const Font f(fontdata::kSmall);
  return f;
}
const Font& fontHeading() {
  static const Font f(fontdata::kHeading);
  return f;
}
const Font& fontDigits() {
  static const Font f(fontdata::kDigits);
  return f;
}

}  // namespace re
