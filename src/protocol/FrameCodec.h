// Message framing for BLE (BLE_PROTOCOL.md section 4): splitting a message
// into ATT-sized frames and reassembling it. No heap allocation.
#pragma once

#include <cstddef>
#include <cstdint>

#include "protocol_config.h"

namespace proto {

inline void putU16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
}
inline void putU32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
inline uint16_t getU16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
inline uint32_t getU32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

// Clamp a frame size (ATT_MTU - 3) into the supported range.
size_t clampFrameSize(size_t frameSize);

// Produces the frames of one message. The message buffer must stay valid
// until all frames were taken.
class FrameEncoder {
 public:
  void begin(const uint8_t* message, size_t length, uint8_t txId, size_t frameSize);
  bool active() const { return msg_ != nullptr && nextSeq_ < count_; }
  // Writes the next frame into out (capacity >= frame size). Returns its
  // length, or 0 when all frames were produced.
  size_t next(uint8_t* out);
  // Continue with frame `seq` (after a SEQ nack).
  void seek(uint16_t seq) { nextSeq_ = seq < count_ ? seq : count_; }
  uint16_t frameCount() const { return count_; }
  uint16_t nextSeq() const { return nextSeq_; }
  uint8_t txId() const { return tx_; }
  uint32_t crc() const { return crc_; }
  void clear() { msg_ = nullptr; }

  static uint16_t framesFor(size_t length, size_t frameSize);

 private:
  const uint8_t* msg_ = nullptr;
  size_t len_ = 0;
  size_t frame_ = kMinFrameSize;
  uint8_t tx_ = 0;
  uint16_t count_ = 0;
  uint16_t nextSeq_ = 0;
  uint32_t crc_ = 0;
};

enum class FeedResult : uint8_t {
  Incomplete,   // frame accepted, message not complete yet
  Complete,     // message complete and CRC valid -> data()/length()
  Duplicate,    // repeated frame, ignored
  Ignored,      // frame without a started message / foreign tx / malformed header
  Gap,          // frame(s) missing -> nack SEQ with resume = expectedSeq()
  BadLength,    // length 0 or overflow -> nack LENGTH
  TooLarge,     // announced length exceeds the buffer -> nack TOO_LARGE
  BadCrc,       // complete but CRC mismatch -> nack CRC
};

const char* feedResultName(FeedResult r);

class FrameAssembler {
 public:
  FrameAssembler(uint8_t* buffer, size_t capacity) : buf_(buffer), cap_(capacity) {}

  FeedResult feed(const uint8_t* frame, size_t len, uint32_t nowMs);
  // Drops an incomplete message after the reassembly timeout. Returns true
  // (and the tx id) if one was dropped.
  bool checkTimeout(uint32_t nowMs, uint8_t& droppedTx);
  void reset() { active_ = false; }

  bool active() const { return active_; }
  uint8_t txId() const { return tx_; }
  uint16_t expectedSeq() const { return expected_; }
  const uint8_t* data() const { return buf_; }
  size_t length() const { return total_; }
  uint32_t crc() const { return crc_; }

 private:
  uint8_t* buf_;
  size_t cap_;
  bool active_ = false;
  uint8_t tx_ = 0;
  uint16_t expected_ = 0;
  size_t total_ = 0;
  size_t got_ = 0;
  uint32_t crc_ = 0;
  uint32_t lastMs_ = 0;
};

}  // namespace proto
