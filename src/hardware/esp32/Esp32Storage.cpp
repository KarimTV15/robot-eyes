#include "Esp32Storage.h"

#include <FS.h>
#include <LittleFS.h>

namespace re {

namespace {
constexpr const char* kPartitionLabel = "spiffs";  // data partition name in default_16MB.csv
constexpr const char* kDir = "/todo";
}  // namespace

bool LittleFsFiles::begin() {
  // formatOnFail = true: an empty / never-formatted partition is formatted once.
  mounted_ = LittleFS.begin(true, "/littlefs", 5, kPartitionLabel);
  if (mounted_ && !LittleFS.exists(kDir)) LittleFS.mkdir(kDir);
  return mounted_;
}

bool LittleFsFiles::readFile(const char* path, uint8_t* buffer, size_t capacity, size_t& length) {
  if (!mounted_ || !LittleFS.exists(path)) return false;
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  const size_t size = f.size();
  if (size > capacity) {
    f.close();
    return false;
  }
  const size_t n = f.read(buffer, size);
  f.close();
  if (n != size) return false;
  length = n;
  return true;
}

bool LittleFsFiles::writeFile(const char* path, const uint8_t* data, size_t length) {
  if (!mounted_) return false;
  File f = LittleFS.open(path, "w");
  if (!f) return false;
  const size_t n = f.write(data, length);
  f.flush();
  f.close();
  return n == length;
}

size_t LittleFsFiles::totalBytes() const { return mounted_ ? LittleFS.totalBytes() : 0; }
size_t LittleFsFiles::usedBytes() const { return mounted_ ? LittleFS.usedBytes() : 0; }

}  // namespace re
