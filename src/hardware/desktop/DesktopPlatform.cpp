#include "DesktopPlatform.h"

#include <chrono>
#include <cmath>
#include <cstdio>

#include "config.h"

namespace re {

// ------------------------------------------------------------- backlight --
void DesktopBacklight::setLevel(float level) {
  if (level < 0.0f) level = 0.0f;
  if (level > 1.0f) level = 1.0f;
  if (level != level_) ++changes_;
  level_ = level;
}

// --------------------------------------------------------------- display --
DesktopDisplay::DesktopDisplay(int width, int height, IHostWindow* host,
                               const DesktopBacklight* backlight)
    : w_(width), h_(height), host_(host), backlight_(backlight),
      xrgb_(static_cast<size_t>(width) * height, 0u), mask_(static_cast<size_t>(width) * height, 0) {
  const float cx = width * 0.5f, cy = height * 0.5f;
  const float r = cfg::kClipRadius;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
      float d = std::sqrt(dx * dx + dy * dy);
      uint8_t m = 0;
      if (d <= r) m = 1;
      else if (d <= r + 2.0f) m = 2;
      mask_[static_cast<size_t>(y) * width + x] = m;
    }
  }
}

void DesktopDisplay::present(const Canvas& canvas, const Rect& region) {
  ++presents_;
  lastRegion_ = region;
  const float awake = cfg::kBacklightAwake > 0.0f ? cfg::kBacklightAwake : 1.0f;
  float bright = backlight_ ? backlight_->level() / awake : 1.0f;
  if (bright > 1.0f) bright = 1.0f;
  if (bright < 0.0f) bright = 0.0f;
  const int scale = static_cast<int>(bright * 256.0f + 0.5f);
  const uint16_t* src = canvas.data();
  // Brightness can change every frame, so convert the whole frame (cheap on desktop).
  for (int i = 0; i < w_ * h_; ++i) {
    uint8_t m = mask_[static_cast<size_t>(i)];
    if (bezel_ && m == 0) {
      xrgb_[static_cast<size_t>(i)] = 0x001A1A1Eu;
      continue;
    }
    if (bezel_ && m == 2) {
      xrgb_[static_cast<size_t>(i)] = 0x0030303Au;
      continue;
    }
    uint8_t r, g, b;
    unpackRGB565(src[i], r, g, b);
    r = static_cast<uint8_t>((r * scale) >> 8);
    g = static_cast<uint8_t>((g * scale) >> 8);
    b = static_cast<uint8_t>((b * scale) >> 8);
    xrgb_[static_cast<size_t>(i)] = (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
  }
  if (host_) host_->present(xrgb_.data());
}

// ----------------------------------------------------------------- touch --
void DesktopTouch::set(bool pressed, int x, int y) {
  sample_.pressed = pressed;
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  if (x >= cfg::kDisplayWidth) x = cfg::kDisplayWidth - 1;
  if (y >= cfg::kDisplayHeight) y = cfg::kDisplayHeight - 1;
  sample_.x = static_cast<int16_t>(x);
  sample_.y = static_cast<int16_t>(y);
}

// ----------------------------------------------------------------- clock --
namespace {
uint64_t steadyMicros() {
  using namespace std::chrono;
  return static_cast<uint64_t>(duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
}
}  // namespace

DesktopClock::DesktopClock() : startUs_(steadyMicros()) {}
uint32_t DesktopClock::millis() const { return static_cast<uint32_t>((steadyMicros() - startUs_) / 1000ULL); }
uint64_t DesktopClock::micros() const { return steadyMicros() - startUs_; }

// ---------------------------------------------------------------- output --
void StdOutput::write(const char* text) {
  std::fputs(text, stdout);
  std::fflush(stdout);
}

// ------------------------------------------------------------------- png --
namespace {

uint32_t crcTable[256];
bool crcInit = false;

uint32_t crc32(const uint8_t* data, size_t len, uint32_t crc = 0xFFFFFFFFu) {
  if (!crcInit) {
    for (uint32_t n = 0; n < 256; ++n) {
      uint32_t c = n;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      crcTable[n] = c;
    }
    crcInit = true;
  }
  for (size_t i = 0; i < len; ++i) crc = crcTable[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
  return crc;
}

void put32(std::vector<uint8_t>& v, uint32_t x) {
  v.push_back(static_cast<uint8_t>(x >> 24));
  v.push_back(static_cast<uint8_t>(x >> 16));
  v.push_back(static_cast<uint8_t>(x >> 8));
  v.push_back(static_cast<uint8_t>(x));
}

void chunk(std::vector<uint8_t>& out, const char* type, const std::vector<uint8_t>& data) {
  put32(out, static_cast<uint32_t>(data.size()));
  std::vector<uint8_t> td(type, type + 4);
  td.insert(td.end(), data.begin(), data.end());
  out.insert(out.end(), td.begin(), td.end());
  put32(out, crc32(td.data(), td.size()) ^ 0xFFFFFFFFu);
}

}  // namespace

bool writePngRGB565(const char* path, const uint16_t* pixels, int width, int height) {
  std::vector<uint8_t> raw;
  raw.reserve(static_cast<size_t>(height) * (1 + width * 3));
  for (int y = 0; y < height; ++y) {
    raw.push_back(0);  // filter: none
    for (int x = 0; x < width; ++x) {
      uint8_t r, g, b;
      unpackRGB565(pixels[y * width + x], r, g, b);
      raw.push_back(r);
      raw.push_back(g);
      raw.push_back(b);
    }
  }
  // zlib stream with stored (uncompressed) deflate blocks.
  std::vector<uint8_t> z;
  z.push_back(0x78);
  z.push_back(0x01);
  size_t pos = 0;
  while (pos < raw.size() || raw.empty()) {
    size_t n = raw.size() - pos;
    if (n > 65535) n = 65535;
    bool last = pos + n >= raw.size();
    z.push_back(last ? 1 : 0);
    z.push_back(static_cast<uint8_t>(n & 0xFF));
    z.push_back(static_cast<uint8_t>(n >> 8));
    z.push_back(static_cast<uint8_t>(~n & 0xFF));
    z.push_back(static_cast<uint8_t>((~n >> 8) & 0xFF));
    z.insert(z.end(), raw.begin() + static_cast<long>(pos), raw.begin() + static_cast<long>(pos + n));
    pos += n;
    if (last) break;
  }
  uint32_t a = 1, b = 0;
  for (uint8_t c : raw) {
    a = (a + c) % 65521u;
    b = (b + a) % 65521u;
  }
  put32(z, (b << 16) | a);

  std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  std::vector<uint8_t> ihdr;
  put32(ihdr, static_cast<uint32_t>(width));
  put32(ihdr, static_cast<uint32_t>(height));
  ihdr.push_back(8);  // bit depth
  ihdr.push_back(2);  // color type RGB
  ihdr.push_back(0);
  ihdr.push_back(0);
  ihdr.push_back(0);
  chunk(png, "IHDR", ihdr);
  chunk(png, "IDAT", z);
  chunk(png, "IEND", {});

  FILE* f = std::fopen(path, "wb");
  if (!f) return false;
  size_t written = std::fwrite(png.data(), 1, png.size(), f);
  std::fclose(f);
  return written == png.size();
}

bool readPngRGB(const char* path, std::vector<uint8_t>& rgb, int& width, int& height) {
  FILE* f = std::fopen(path, "rb");
  if (!f) return false;
  std::vector<uint8_t> file;
  uint8_t buf[4096];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) file.insert(file.end(), buf, buf + n);
  std::fclose(f);
  if (file.size() < 8) return false;
  auto rd32 = [&](size_t p) {
    return (static_cast<uint32_t>(file[p]) << 24) | (static_cast<uint32_t>(file[p + 1]) << 16) |
           (static_cast<uint32_t>(file[p + 2]) << 8) | file[p + 3];
  };
  std::vector<uint8_t> z;
  size_t p = 8;
  width = height = 0;
  while (p + 8 <= file.size()) {
    uint32_t len = rd32(p);
    const char* type = reinterpret_cast<const char*>(&file[p + 4]);
    if (p + 12 + len > file.size()) return false;
    if (type[0] == 'I' && type[1] == 'H' && type[2] == 'D' && type[3] == 'R') {
      width = static_cast<int>(rd32(p + 8));
      height = static_cast<int>(rd32(p + 12));
      if (file[p + 16] != 8 || file[p + 17] != 2) return false;
    } else if (type[0] == 'I' && type[1] == 'D' && type[2] == 'A' && type[3] == 'T') {
      z.insert(z.end(), file.begin() + static_cast<long>(p + 8), file.begin() + static_cast<long>(p + 8 + len));
    }
    p += 12 + len;
  }
  if (width <= 0 || height <= 0 || z.size() < 2) return false;
  std::vector<uint8_t> raw;
  size_t q = 2;
  for (;;) {
    if (q + 5 > z.size()) return false;
    uint8_t hdr = z[q];
    if ((hdr & 0x06) != 0) return false;  // only stored blocks supported
    uint32_t blen = z[q + 1] | (static_cast<uint32_t>(z[q + 2]) << 8);
    q += 5;
    if (q + blen > z.size()) return false;
    raw.insert(raw.end(), z.begin() + static_cast<long>(q), z.begin() + static_cast<long>(q + blen));
    q += blen;
    if (hdr & 1) break;
  }
  const size_t stride = 1 + static_cast<size_t>(width) * 3;
  if (raw.size() < stride * height) return false;
  rgb.assign(static_cast<size_t>(width) * height * 3, 0);
  for (int y = 0; y < height; ++y) {
    if (raw[y * stride] != 0) return false;
    for (int i = 0; i < width * 3; ++i) rgb[static_cast<size_t>(y) * width * 3 + i] = raw[y * stride + 1 + i];
  }
  return true;
}

}  // namespace re
