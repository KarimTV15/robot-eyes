// Message framing of BLE_PROTOCOL.md section 4. Mirrors src/protocol/FrameCodec.cpp
// (the robot side); the interop tests run both against each other.
import { FRAMING } from './generated';

const CRC_TABLE = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    t[n] = c >>> 0;
  }
  return t;
})();

/** CRC-32 (IEEE 802.3), identical to zlib's crc32 and src/protocol/Crc32.h. */
export function crc32(data: Uint8Array): number {
  let crc = 0xffffffff;
  for (let i = 0; i < data.length; i++) crc = CRC_TABLE[(crc ^ data[i]) & 0xff] ^ (crc >>> 8);
  return (crc ^ 0xffffffff) >>> 0;
}

export function clampFrameSize(size: number): number {
  if (!Number.isFinite(size)) return FRAMING.minFrameSize;
  return Math.max(FRAMING.minFrameSize, Math.min(FRAMING.maxFrameSize, Math.floor(size)));
}

export function framesFor(length: number, frameSize: number): number {
  const f = clampFrameSize(frameSize);
  const first = f - FRAMING.firstHeaderSize;
  if (length <= first) return 1;
  const per = f - FRAMING.nextHeaderSize;
  return 1 + Math.ceil((length - first) / per);
}

/** Splits one message into frames. */
export class FrameEncoder {
  private msg: Uint8Array = new Uint8Array(0);
  private frame: number = FRAMING.minFrameSize;
  private crc = 0;
  private count = 0;
  private nextSeq = 0;
  tx = 0;

  begin(message: Uint8Array, tx: number, frameSize: number): void {
    if (message.length === 0 || message.length > FRAMING.maxMessageSize) throw new Error('message size out of range');
    if (tx < 1 || tx > 255) throw new Error('tx must be 1..255');
    this.msg = message;
    this.tx = tx;
    this.frame = clampFrameSize(frameSize);
    this.count = framesFor(message.length, this.frame);
    this.nextSeq = 0;
    this.crc = crc32(message);
  }
  get active(): boolean {
    return this.nextSeq < this.count;
  }
  get frameCount(): number {
    return this.count;
  }
  get sentFrames(): number {
    return this.nextSeq;
  }
  /** Continue from frame `seq` (after a SEQ nack). */
  seek(seq: number): void {
    if (seq >= 0 && seq <= this.count) this.nextSeq = seq;
  }
  next(): Uint8Array | null {
    if (!this.active) return null;
    const seq = this.nextSeq++;
    const first = this.frame - FRAMING.firstHeaderSize;
    const per = this.frame - FRAMING.nextHeaderSize;
    if (seq === 0) {
      const n = Math.min(this.msg.length, first);
      const out = new Uint8Array(FRAMING.firstHeaderSize + n);
      const v = new DataView(out.buffer);
      out[0] = FRAMING.frameMagic;
      out[1] = this.tx;
      v.setUint16(2, 0, true);
      v.setUint32(4, this.msg.length, true);
      v.setUint32(8, this.crc, true);
      out.set(this.msg.subarray(0, n), FRAMING.firstHeaderSize);
      return out;
    }
    const off = first + (seq - 1) * per;
    if (off >= this.msg.length) return null;
    const n = Math.min(this.msg.length - off, per);
    const out = new Uint8Array(FRAMING.nextHeaderSize + n);
    out[0] = FRAMING.frameMagic;
    out[1] = this.tx;
    new DataView(out.buffer).setUint16(2, seq, true);
    out.set(this.msg.subarray(off, off + n), FRAMING.nextHeaderSize);
    return out;
  }
}

export type FeedResult = 'incomplete' | 'complete' | 'duplicate' | 'ignored' | 'gap' | 'bad-length' | 'too-large' | 'bad-crc';

/** Reassembles frames into a message (robot -> app notifications). */
export class FrameAssembler {
  private buf: Uint8Array;
  private active = false;
  private total = 0;
  private got = 0;
  private expected = 0;
  private crc = 0;
  private lastMs = 0;
  tx = 0;

  constructor(capacity: number = FRAMING.maxMessageSize) {
    this.buf = new Uint8Array(capacity);
  }
  reset(): void {
    this.active = false;
  }
  feed(frame: Uint8Array, nowMs: number): FeedResult {
    if (frame.length < FRAMING.nextHeaderSize || frame[0] !== FRAMING.frameMagic || frame[1] === 0) return 'ignored';
    const v = new DataView(frame.buffer, frame.byteOffset, frame.byteLength);
    const tx = frame[1];
    const seq = v.getUint16(2, true);
    if (seq === 0) {
      if (frame.length < FRAMING.firstHeaderSize) return 'ignored';
      const total = v.getUint32(4, true);
      this.active = false;
      this.tx = tx;
      if (total === 0) return 'bad-length';
      if (total > this.buf.length || total > FRAMING.maxMessageSize) return 'too-large';
      const n = frame.length - FRAMING.firstHeaderSize;
      if (n > total) return 'bad-length';
      this.total = total;
      this.crc = v.getUint32(8, true);
      this.buf.set(frame.subarray(FRAMING.firstHeaderSize), 0);
      this.got = n;
      this.expected = 1;
      this.lastMs = nowMs;
      this.active = true;
    } else {
      if (!this.active || tx !== this.tx) return 'ignored';
      if (seq < this.expected) return 'duplicate';
      if (seq > this.expected) {
        this.lastMs = nowMs;
        return 'gap';
      }
      const n = frame.length - FRAMING.nextHeaderSize;
      if (this.got + n > this.total) {
        this.active = false;
        return 'bad-length';
      }
      this.buf.set(frame.subarray(FRAMING.nextHeaderSize), this.got);
      this.got += n;
      this.expected++;
      this.lastMs = nowMs;
    }
    if (this.got < this.total) return 'incomplete';
    this.active = false;
    if (crc32(this.buf.subarray(0, this.total)) !== this.crc) return 'bad-crc';
    return 'complete';
  }
  /** The last complete message (valid after feed() returned 'complete'). */
  message(): Uint8Array {
    return this.buf.slice(0, this.total);
  }
  get expectedSeq(): number {
    return this.expected;
  }
  timedOut(nowMs: number): boolean {
    if (!this.active || nowMs - this.lastMs < FRAMING.reassemblyTimeoutMs) return false;
    this.active = false;
    return true;
  }
}
