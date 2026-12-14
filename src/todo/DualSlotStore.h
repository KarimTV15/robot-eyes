// IFileStore that never depends on rename semantics: every name is kept in two
// slot files (A/B). A write goes to the older slot, with a generation counter
// and a CRC over the payload. Reading returns the newest slot that is intact.
// A power loss or a torn write therefore always leaves the previous valid
// content readable. Used on the ESP32 (LittleFS); tested on the desktop.
#pragma once

#include <cstddef>
#include <cstdint>

#include "TodoStorage.h"

namespace re {

// Minimal raw file access supplied by the platform.
class IRawFiles {
 public:
  virtual ~IRawFiles() = default;
  // Reads the whole file. false if missing/unreadable or larger than capacity.
  virtual bool readFile(const char* path, uint8_t* buffer, size_t capacity, size_t& length) = 0;
  // Creates/truncates and writes the file, flushing it. false on any error.
  virtual bool writeFile(const char* path, const uint8_t* data, size_t length) = 0;
};

class DualSlotStore : public IFileStore {
 public:
  static constexpr size_t kHeaderSize = 16;  // "RSL1" | gen | length | crc32
  // scratch must hold kHeaderSize + the largest payload.
  DualSlotStore(IRawFiles& files, const char* directory, uint8_t* scratch, size_t scratchSize);

  bool read(const char* name, uint8_t* buffer, size_t capacity, size_t& length) override;
  bool writeAtomic(const char* name, const uint8_t* data, size_t length) override;

  // Diagnostics: generation of the slot read/written last.
  uint32_t lastGeneration() const { return lastGen_; }

 private:
  // Validates a slot; on success copies the payload into out (if non-null).
  bool loadSlot(const char* name, char slot, uint32_t& gen, uint8_t* out, size_t cap, size_t& len);
  void slotPath(const char* name, char slot, char* out, size_t cap) const;

  IRawFiles& files_;
  const char* dir_;
  uint8_t* scratch_;
  size_t scratchSize_;
  uint32_t lastGen_ = 0;
};

}  // namespace re
