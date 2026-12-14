import { describe, expect, it } from 'vitest';
import { FrameAssembler, FrameEncoder, clampFrameSize, crc32, framesFor } from '../src/protocol/frames';
import { FRAMING } from '../src/protocol/generated';

const text = (s: string) => new TextEncoder().encode(s);

function frames(msg: Uint8Array, tx: number, size: number): Uint8Array[] {
  const e = new FrameEncoder();
  e.begin(msg, tx, size);
  const out: Uint8Array[] = [];
  for (let f = e.next(); f; f = e.next()) out.push(f);
  return out;
}

function message(len: number, seed = 1): Uint8Array {
  const m = new Uint8Array(len);
  let x = seed;
  for (let i = 0; i < len; i++) {
    x = (x * 1103515245 + 12345) >>> 0;
    m[i] = x >>> 24;
  }
  return m;
}

describe('crc32', () => {
  it('matches the IEEE check value and zlib', () => {
    expect(crc32(text('123456789'))).toBe(0xcbf43926);
    expect(crc32(new Uint8Array(0))).toBe(0);
    expect(crc32(text('The quick brown fox jumps over the lazy dog'))).toBe(0x414fa339);
  });
});

describe('frame encoder / assembler', () => {
  it('round-trips messages at every frame size and length edge', () => {
    for (const size of [20, 21, 23, 64, 182, 244]) {
      const first = size - FRAMING.firstHeaderSize;
      const per = size - FRAMING.nextHeaderSize;
      for (const len of [1, first - 1, first, first + 1, first + per, first + per + 1, 1000, 32768]) {
        const msg = message(len, len + size);
        const fs = frames(msg, 7, size);
        expect(fs.length).toBe(framesFor(len, size));
        for (const f of fs) expect(f.length).toBeLessThanOrEqual(size);
        const a = new FrameAssembler();
        let r = '';
        for (const f of fs) r = a.feed(f, 0);
        expect(r).toBe('complete');
        expect(a.message()).toEqual(msg);
      }
    }
  });

  it('writes the documented header layout', () => {
    const fs = frames(text('{"type":"hello"}'), 0x2a, 20);
    const v = new DataView(fs[0].buffer);
    expect(fs[0][0]).toBe(0xb1);
    expect(fs[0][1]).toBe(0x2a);
    expect(v.getUint16(2, true)).toBe(0);
    expect(v.getUint32(4, true)).toBe(16);
    expect(v.getUint32(8, true)).toBe(crc32(text('{"type":"hello"}')));
    expect(new DataView(fs[1].buffer).getUint16(2, true)).toBe(1);
  });

  it('clamps frame sizes to 20..244', () => {
    expect(clampFrameSize(5)).toBe(20);
    expect(clampFrameSize(517)).toBe(244);
    expect(clampFrameSize(NaN)).toBe(20);
  });

  it('detects duplicates, gaps, corruption, bad lengths', () => {
    const msg = message(300);
    const fs = frames(msg, 3, 40);
    const a = new FrameAssembler();
    expect(a.feed(fs[0], 0)).toBe('incomplete');
    expect(a.feed(fs[1], 0)).toBe('incomplete');
    expect(a.feed(fs[1], 0)).toBe('duplicate');
    expect(a.feed(fs[3], 0)).toBe('gap');
    expect(a.expectedSeq).toBe(2);
    let r = '';
    for (const f of fs.slice(2)) r = a.feed(f, 0);
    expect(r).toBe('complete');

    // corrupted payload byte -> CRC error
    const bad = fs.map((f) => f.slice());
    bad[2][10] ^= 0x40;
    const b = new FrameAssembler();
    for (const f of bad) r = b.feed(f, 0);
    expect(r).toBe('bad-crc');

    // continuation without start, wrong magic, tx 0
    const c = new FrameAssembler();
    expect(c.feed(fs[1], 0)).toBe('ignored');
    expect(c.feed(new Uint8Array([0xb2, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1]), 0)).toBe('ignored');
    expect(c.feed(new Uint8Array([0xb1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1]), 0)).toBe('ignored');

    // declared length 0 / too large / more data than declared
    const hdr = (total: number, payload: number) => {
      const f = new Uint8Array(12 + payload);
      f[0] = 0xb1;
      f[1] = 9;
      new DataView(f.buffer).setUint32(4, total, true);
      return f;
    };
    expect(c.feed(hdr(0, 1), 0)).toBe('bad-length');
    expect(c.feed(hdr(FRAMING.maxMessageSize + 1, 1), 0)).toBe('too-large');
    expect(c.feed(hdr(2, 5), 0)).toBe('bad-length');
  });

  it('restarts on a new seq 0 and resumes after seek', () => {
    const msg = message(200);
    const e = new FrameEncoder();
    e.begin(msg, 5, 30);
    const a = new FrameAssembler();
    a.feed(e.next()!, 0);
    a.feed(e.next()!, 0);
    e.next(); // "lost"
    const gap = a.feed(e.next()!, 0);
    expect(gap).toBe('gap');
    e.seek(a.expectedSeq);
    let r = '';
    for (let f = e.next(); f; f = e.next()) r = a.feed(f, 0);
    expect(r).toBe('complete');
    expect(a.message()).toEqual(msg);
  });

  it('times out an incomplete message', () => {
    const fs = frames(message(100), 1, 20);
    const a = new FrameAssembler();
    a.feed(fs[0], 1000);
    expect(a.timedOut(1000 + FRAMING.reassemblyTimeoutMs - 1)).toBe(false);
    expect(a.timedOut(1000 + FRAMING.reassemblyTimeoutMs)).toBe(true);
    expect(a.feed(fs[1], 6000)).toBe('ignored');
  });

  it('rejects invalid encoder input', () => {
    const e = new FrameEncoder();
    expect(() => e.begin(new Uint8Array(0), 1, 20)).toThrow();
    expect(() => e.begin(new Uint8Array(FRAMING.maxMessageSize + 1), 1, 20)).toThrow();
    expect(() => e.begin(new Uint8Array(4), 0, 20)).toThrow();
  });
});
