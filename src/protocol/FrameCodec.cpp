#include "FrameCodec.h"

#include <cstring>

#include "Crc32.h"

namespace proto {

size_t clampFrameSize(size_t frameSize) {
  if (frameSize < kMinFrameSize) return kMinFrameSize;
  if (frameSize > kMaxFrameSize) return kMaxFrameSize;
  return frameSize;
}

uint16_t FrameEncoder::framesFor(size_t length, size_t frameSize) {
  frameSize = clampFrameSize(frameSize);
  const size_t first = frameSize - kFirstHeaderSize;
  if (length <= first) return 1;
  const size_t rest = length - first;
  const size_t per = frameSize - kNextHeaderSize;
  return static_cast<uint16_t>(1 + (rest + per - 1) / per);
}

void FrameEncoder::begin(const uint8_t* message, size_t length, uint8_t txId, size_t frameSize) {
  msg_ = message;
  len_ = length;
  frame_ = clampFrameSize(frameSize);
  tx_ = txId;
  count_ = framesFor(length, frame_);
  nextSeq_ = 0;
  crc_ = crc32(message, length);
}

size_t FrameEncoder::next(uint8_t* out) {
  if (!active()) return 0;
  const uint16_t seq = nextSeq_++;
  const size_t first = frame_ - kFirstHeaderSize;
  const size_t per = frame_ - kNextHeaderSize;
  out[0] = kFrameMagic;
  out[1] = tx_;
  putU16(out + 2, seq);
  if (seq == 0) {
    putU32(out + 4, static_cast<uint32_t>(len_));
    putU32(out + 8, crc_);
    const size_t n = len_ < first ? len_ : first;
    std::memcpy(out + kFirstHeaderSize, msg_, n);
    return kFirstHeaderSize + n;
  }
  const size_t off = first + (static_cast<size_t>(seq) - 1) * per;
  if (off >= len_) return 0;
  const size_t n = len_ - off < per ? len_ - off : per;
  std::memcpy(out + kNextHeaderSize, msg_ + off, n);
  return kNextHeaderSize + n;
}

const char* feedResultName(FeedResult r) {
  switch (r) {
    case FeedResult::Incomplete: return "incomplete";
    case FeedResult::Complete: return "complete";
    case FeedResult::Duplicate: return "duplicate";
    case FeedResult::Ignored: return "ignored";
    case FeedResult::Gap: return "gap";
    case FeedResult::BadLength: return "bad-length";
    case FeedResult::TooLarge: return "too-large";
    case FeedResult::BadCrc: return "bad-crc";
  }
  return "?";
}

FeedResult FrameAssembler::feed(const uint8_t* frame, size_t len, uint32_t nowMs) {
  if (!frame || len < kNextHeaderSize || frame[0] != kFrameMagic || frame[1] == 0) return FeedResult::Ignored;
  const uint8_t tx = frame[1];
  const uint16_t seq = getU16(frame + 2);
  if (seq == 0) {
    if (len < kFirstHeaderSize) return FeedResult::Ignored;
    const uint32_t total = getU32(frame + 4);
    active_ = false;
    tx_ = tx;
    if (total == 0) return FeedResult::BadLength;
    if (total > cap_ || total > kMaxMessageSize) return FeedResult::TooLarge;
    const size_t n = len - kFirstHeaderSize;
    if (n > total) return FeedResult::BadLength;
    total_ = total;
    crc_ = getU32(frame + 8);
    std::memcpy(buf_, frame + kFirstHeaderSize, n);
    got_ = n;
    expected_ = 1;
    lastMs_ = nowMs;
    active_ = true;
  } else {
    if (!active_ || tx != tx_) return FeedResult::Ignored;
    if (seq < expected_) return FeedResult::Duplicate;
    if (seq > expected_) {
      lastMs_ = nowMs;
      return FeedResult::Gap;
    }
    const size_t n = len - kNextHeaderSize;
    if (got_ + n > total_) {
      active_ = false;
      return FeedResult::BadLength;
    }
    std::memcpy(buf_ + got_, frame + kNextHeaderSize, n);
    got_ += n;
    ++expected_;
    lastMs_ = nowMs;
  }
  if (got_ < total_) return FeedResult::Incomplete;
  active_ = false;
  if (crc32(buf_, total_) != crc_) return FeedResult::BadCrc;
  return FeedResult::Complete;
}

bool FrameAssembler::checkTimeout(uint32_t nowMs, uint8_t& droppedTx) {
  if (!active_ || nowMs - lastMs_ < kReassemblyTimeoutMs) return false;
  active_ = false;
  droppedTx = tx_;
  return true;
}

}  // namespace proto
