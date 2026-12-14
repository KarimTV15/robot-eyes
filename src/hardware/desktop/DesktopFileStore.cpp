#include "DesktopFileStore.h"

#include <cstdio>
#include <cstring>

#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace re {

DesktopFileStore::DesktopFileStore(const char* directory) {
  std::snprintf(dir_, sizeof(dir_), "%s", directory ? directory : ".");
#ifdef _WIN32
  _mkdir(dir_);
#else
  mkdir(dir_, 0755);
#endif
}

void DesktopFileStore::path(const char* name, const char* suffix, char* out, size_t cap) const {
  std::snprintf(out, cap, "%s/%s%s", dir_, name, suffix);
}

bool DesktopFileStore::read(const char* name, uint8_t* buffer, size_t capacity, size_t& length) {
  char p[300];
  path(name, "", p, sizeof(p));
  std::FILE* f = std::fopen(p, "rb");
  if (!f) return false;
  const size_t n = std::fread(buffer, 1, capacity, f);
  const bool more = std::fgetc(f) != EOF;  // file larger than the buffer
  std::fclose(f);
  if (more) return false;
  length = n;
  return true;
}

bool DesktopFileStore::writeAtomic(const char* name, const uint8_t* data, size_t length) {
  char tmp[300], dst[300];
  path(name, ".tmp", tmp, sizeof(tmp));
  path(name, "", dst, sizeof(dst));
  std::FILE* f = std::fopen(tmp, "wb");
  if (!f) return false;
  const bool ok = std::fwrite(data, 1, length, f) == length && std::fflush(f) == 0;
  std::fclose(f);
  if (!ok) {
    std::remove(tmp);
    return false;
  }
#ifdef _WIN32
  if (!MoveFileExA(tmp, dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    std::remove(tmp);
    return false;
  }
#else
  if (std::rename(tmp, dst) != 0) {
    std::remove(tmp);
    return false;
  }
#endif
  return true;
}

}  // namespace re
