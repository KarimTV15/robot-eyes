// IFileStore on the desktop file system: one file per name inside a folder,
// replaced atomically (write temp file, flush, rename over the old one).
#pragma once

#include "../../todo/TodoStorage.h"

namespace re {

class DesktopFileStore : public IFileStore {
 public:
  explicit DesktopFileStore(const char* directory);
  bool read(const char* name, uint8_t* buffer, size_t capacity, size_t& length) override;
  bool writeAtomic(const char* name, const uint8_t* data, size_t length) override;
  const char* directory() const { return dir_; }

 private:
  void path(const char* name, const char* suffix, char* out, size_t cap) const;
  char dir_[260] = {};
};

}  // namespace re
