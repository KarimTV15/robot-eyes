#include "DesktopSettings.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace re {

DesktopSettings::DesktopSettings(std::string path) : path_(std::move(path)) {
  if (path_.empty()) return;
  std::FILE* f = std::fopen(path_.c_str(), "rb");
  if (!f) return;
  char line[128];
  while (std::fgets(line, sizeof(line), f)) {
    char* eq = std::strchr(line, '=');
    if (!eq) continue;
    *eq = '\0';
    values_[line] = static_cast<uint32_t>(std::strtoul(eq + 1, nullptr, 10));
  }
  std::fclose(f);
}

uint32_t DesktopSettings::getU32(const char* key, uint32_t fallback) {
  const auto it = values_.find(key);
  return it == values_.end() ? fallback : it->second;
}

void DesktopSettings::setU32(const char* key, uint32_t value) {
  values_[key] = value;
  save();
}

void DesktopSettings::save() const {
  if (path_.empty()) return;
  std::FILE* f = std::fopen(path_.c_str(), "wb");
  if (!f) return;
  for (const auto& kv : values_) std::fprintf(f, "%s=%lu\n", kv.first.c_str(), static_cast<unsigned long>(kv.second));
  std::fclose(f);
}

}  // namespace re
