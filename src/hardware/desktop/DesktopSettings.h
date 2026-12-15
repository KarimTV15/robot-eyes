// ISettings for the emulator: "key=value" lines in a small text file (in
// the emulator's data folder). Without a path the values live in memory.
#pragma once

#include <map>
#include <string>

#include "../../common/ISettings.h"

namespace re {

class DesktopSettings : public ISettings {
 public:
  explicit DesktopSettings(std::string path = std::string());
  uint32_t getU32(const char* key, uint32_t fallback) override;
  void setU32(const char* key, uint32_t value) override;

 private:
  void save() const;
  std::string path_;
  std::map<std::string, uint32_t> values_;
};

}  // namespace re
