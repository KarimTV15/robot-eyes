// Persistent storage of the robot's to-do state.
//
// IFileStore is the platform part (desktop: files, ESP32: LittleFS, tests:
// memory). writeAtomic must either fully replace the file or leave the old
// content untouched (write temp file + rename).
#pragma once

#include <cstddef>
#include <cstdint>

#include "TodoModel.h"

namespace re {

class IFileStore {
 public:
  virtual ~IFileStore() = default;
  virtual bool read(const char* name, uint8_t* buffer, size_t capacity, size_t& length) = 0;
  virtual bool writeAtomic(const char* name, const uint8_t* data, size_t length) = 0;

  // Asynchronous variant, so a slow flash write never stalls rendering
  // (ESP32: a background task). Returns 1 = written, 0 = failed, -1 = still
  // running: poll with pollWrite() until it returns 0 or 1. `data` must stay
  // unchanged until then. The default writes synchronously.
  virtual int beginWriteAtomic(const char* name, const uint8_t* data, size_t length) {
    return writeAtomic(name, data, length) ? 1 : 0;
  }
  virtual int pollWrite() { return 1; }
};

// Binary, versioned, CRC-protected encoding of TodoState.
// Layout: "RTD1" | u16 version | payload | u32 crc32(all previous bytes)
namespace todocodec {
constexpr const char* kFileName = "todo.bin";
// Upper bound of an encoded state (used to size buffers).
size_t maxEncodedSize();
size_t encode(const TodoState& s, uint8_t* out, size_t cap);  // 0 = does not fit
bool decode(const uint8_t* data, size_t len, TodoState& out);
}  // namespace todocodec

// Fixed-size in-memory store (tests, emulator without disk). No heap use.
class MemoryFileStore : public IFileStore {
 public:
  static constexpr size_t kCapacity = 24 * 1024;
  bool read(const char* name, uint8_t* buffer, size_t capacity, size_t& length) override;
  bool writeAtomic(const char* name, const uint8_t* data, size_t length) override;
  int beginWriteAtomic(const char* name, const uint8_t* data, size_t length) override;
  int pollWrite() override;

  // Test hooks.
  void failNextWrite() { failNext_ = true; }
  // Asynchronous writes finish only after `polls` calls of pollWrite().
  void setWriteLatency(int polls) { latency_ = polls; }
  bool writeRunning() const { return pendingPolls_ > 0; }
  bool hasFile() const { return has_; }
  void corrupt(size_t offset) {
    if (has_ && offset < len_) data_[offset] ^= 0x5A;
  }
  void wipe() { has_ = false; }
  uint32_t writes() const { return writes_; }

 private:
  uint8_t data_[kCapacity] = {};
  size_t len_ = 0;
  bool has_ = false;
  bool failNext_ = false;
  uint32_t writes_ = 0;
  int latency_ = 0;
  int pendingPolls_ = 0;
  const uint8_t* pendingData_ = nullptr;
  size_t pendingLen_ = 0;
};

}  // namespace re
