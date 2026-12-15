// Album covers on the web side (MEDIA_INTEGRATION.md): key, message format,
// pixel conversion, catalogue matching and the controller logic. The robot
// side is tested in C++ (test_artwork.cpp); interop.test.ts runs both.
import { describe, expect, it, vi } from 'vitest';
import {
  artworkKey,
  buildCoverMessage,
  centerSquare,
  findCoverUrl,
  rgbaToRgb565,
  storeCountry,
  testPattern,
  type NowPlaying,
} from '../src/media/artwork';
import { CoverController } from '../src/media/coverSync';
import { ARTWORK } from '../src/protocol/generated';
import type { SyncEngine } from '../src/sync/engine';

describe('artwork key and message', () => {
  it('uses the same key as the robot (C++ test_artwork.cpp)', () => {
    expect(artworkKey('The Beatles', 'Abbey Road', 'Come Together')).toBe('b59610f7');
    expect(artworkKey('the beatles', 'ABBEY ROAD', 'Something')).toBe('b59610f7');
    expect(artworkKey('Sängerin Ä', '', 'Lied Ö')).toBe('8cbed1cc');
    expect(artworkKey('', '', '')).toBe('');
  });

  it('builds RART messages: header, size, little-endian pixels, "no cover"', () => {
    const px = new Uint8Array(ARTWORK.size * ARTWORK.size * 2).fill(7);
    const m = buildCoverMessage('b59610f7', px);
    expect(m.length).toBe(ARTWORK.headerSize + px.length);
    expect(new TextDecoder().decode(m.slice(0, 4))).toBe('RART');
    expect([m[4], m[5], m[6], m[7]]).toEqual([ARTWORK.version, ARTWORK.formatRgb565, 96, 96]);
    expect(new TextDecoder().decode(m.slice(8, 16))).toBe('b59610f7');
    const none = buildCoverMessage('b59610f7', null, 'disabled');
    expect(none.length).toBe(ARTWORK.headerSize);
    expect([none[5], none[6]]).toEqual([ARTWORK.formatNone, ARTWORK.reasonDisabled]);
    expect(() => buildCoverMessage('XYZ', null)).toThrow();
    expect(() => buildCoverMessage('b59610f7', new Uint8Array(10))).toThrow();
  });

  it('converts RGBA to RGB565 and crops to the centred square', () => {
    const rgba = new Uint8Array([255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255]);
    expect(Array.from(rgbaToRgb565(rgba))).toEqual([0x00, 0xf8, 0xe0, 0x07, 0x1f, 0x00, 0xff, 0xff]);
    expect(centerSquare(640, 480)).toEqual({ sx: 80, sy: 0, side: 480 });
    expect(centerSquare(300, 300)).toEqual({ sx: 0, sy: 0, side: 300 });
    expect(testPattern('b59610f7').length).toBe(ARTWORK.size * ARTWORK.size * 2);
    expect(storeCountry('de-DE')).toBe('DE');
    expect(storeCountry('en')).toBe('US');
  });
});

function jsonFetch(results: unknown[]) {
  const calls: string[] = [];
  const fn = async (url: string) => {
    calls.push(url);
    return { ok: true, json: async () => ({ results }) };
  };
  return { fn, calls };
}

describe('catalogue lookup', () => {
  it('picks the matching album of the right artist and asks for 192 px', async () => {
    const { fn, calls } = jsonFetch([
      { artistName: 'Tribute Band', collectionName: 'Abbey Road', artworkUrl100: 'https://x/wrong/100x100bb.jpg' },
      { artistName: 'The Beatles', collectionName: 'Abbey Road (Remastered)', artworkUrl100: 'https://x/right/100x100bb.jpg' },
    ]);
    const url = await findCoverUrl({ artist: 'The Beatles', album: 'Abbey Road', title: 'Something' }, fn, 'DE');
    expect(url).toBe('https://x/right/192x192bb.jpg');
    expect(calls).toHaveLength(1);
    expect(calls[0]).toContain('itunes.apple.com/search');
    expect(calls[0]).toContain('entity=album');
    expect(calls[0]).toContain('country=DE');
    // Only artist and album leave the device (not the title, never tasks).
    expect(decodeURIComponent(calls[0])).toContain('term=The Beatles Abbey Road');
    expect(decodeURIComponent(calls[0])).not.toContain('Something');
  });

  it('never takes another artist; searches songs when there is no album', async () => {
    const other = jsonFetch([{ artistName: 'Someone Else', collectionName: 'Abbey Road', artworkUrl100: 'https://x/a/100x100bb.jpg' }]);
    expect(await findCoverUrl({ artist: 'The Beatles', album: 'Abbey Road', title: '' }, other.fn)).toBeNull();
    const song = jsonFetch([{ artistName: 'Künstlerin', trackName: 'Mein Lied', artworkUrl100: 'https://x/s/100x100bb.png' }]);
    expect(await findCoverUrl({ artist: 'Kunstlerin', album: '', title: 'Mein Lied' }, song.fn)).toBe('https://x/s/192x192bb.png');
    expect(song.calls[0]).toContain('entity=song');
  });
});

function fakeEngine() {
  let handler: ((np: NowPlaying) => void) | null = null;
  const sent: Uint8Array[] = [];
  const engine = {
    onNowPlaying(h: (np: NowPlaying) => void) {
      handler = h;
    },
    sendCover: vi.fn(async (msg: Uint8Array) => {
      sent.push(msg);
      return 'stored';
    }),
  };
  const fire = (np: Partial<NowPlaying>) =>
    handler!({ key: 'b59610f7', title: 'Something', artist: 'The Beatles', album: 'Abbey Road', simulated: false, needArt: true, ...np });
  return { engine: engine as unknown as SyncEngine, sent, fire };
}

const flush = () => new Promise((r) => setTimeout(r, 0));
const memoryStorage = () => {
  const m = new Map<string, string>();
  return { getItem: (k: string) => m.get(k) ?? null, setItem: (k: string, v: string) => void m.set(k, v) };
};

describe('CoverController', () => {
  const pixels = () => new Uint8Array(ARTWORK.size * ARTWORK.size * 2).fill(1);

  it('off by default: tells the robot "no cover", contacts nobody', async () => {
    const { engine, sent, fire } = fakeEngine();
    const fetchFn = vi.fn();
    const c = new CoverController(engine, { fetchFn, loadPixels: vi.fn(), toDataUrl: () => 'data:', storage: memoryStorage() });
    expect(c.enabled).toBe(false);
    fire({});
    await flush();
    expect(fetchFn).not.toHaveBeenCalled();
    expect(sent).toHaveLength(1);
    expect(sent[0][5]).toBe(ARTWORK.formatNone);
    expect(sent[0][6]).toBe(ARTWORK.reasonDisabled);
    expect(c.status.state).toBe('disabled');
  });

  it('on: one lookup, cover sent, cached for the next time; switch persists', async () => {
    const { engine, sent, fire } = fakeEngine();
    const storage = memoryStorage();
    const { fn } = jsonFetch([{ artistName: 'The Beatles', collectionName: 'Abbey Road', artworkUrl100: 'https://x/c/100x100bb.jpg' }]);
    const loadPixels = vi.fn(async () => pixels());
    const c = new CoverController(engine, { fetchFn: fn, loadPixels, toDataUrl: () => 'data:', storage });
    c.setEnabled(true);
    expect(storage.getItem('robot-tasks.covers.v1')).toBe('on');
    fire({});
    await vi.waitFor(() => expect(c.status.state).toBe('shown'));
    expect(loadPixels).toHaveBeenCalledWith('https://x/c/192x192bb.jpg');
    expect(sent.at(-1)!.length).toBe(ARTWORK.headerSize + ARTWORK.size * ARTWORK.size * 2);
    expect(c.status.preview).toBe('data:');
    // Another track, then back: from the cache, no second lookup.
    fire({ key: '11111111', album: 'Other', needArt: true });
    await vi.waitFor(() => expect(c.lookups).toBe(2));
    fire({ needArt: true });
    await vi.waitFor(() => expect(c.status.state).toBe('shown'));
    expect(c.lookups).toBe(2);
  });

  it('a track change during the lookup never sends the old cover', async () => {
    const { engine, sent, fire } = fakeEngine();
    let release!: () => void;
    const slow = new Promise<void>((r) => (release = r));
    const loadPixels = vi.fn(async () => {
      await slow;
      return pixels();
    });
    const { fn } = jsonFetch([{ artistName: 'The Beatles', collectionName: 'Abbey Road', artworkUrl100: 'https://x/c/100x100bb.jpg' }]);
    const c = new CoverController(engine, { fetchFn: fn, loadPixels, toDataUrl: () => 'data:', storage: memoryStorage() });
    c.setEnabled(true);
    fire({});
    await flush();
    fire({ key: '22222222', simulated: true }); // next track (a simulated one: test pattern)
    release();
    await vi.waitFor(() => expect(sent.length).toBeGreaterThanOrEqual(1));
    await flush();
    expect(sent.every((m) => new TextDecoder().decode(m.slice(8, 16)) === '22222222')).toBe(true);
  });

  it('offline: nothing is sent (the robot asks again later); simulated tracks are never looked up', async () => {
    const { engine, sent, fire } = fakeEngine();
    const fetchFn = vi.fn(async () => {
      throw new Error('offline');
    });
    const c = new CoverController(engine, { fetchFn, loadPixels: vi.fn(), toDataUrl: () => 'data:', storage: memoryStorage() });
    c.setEnabled(true);
    fire({});
    await vi.waitFor(() => expect(c.status.state).toBe('error'));
    expect(sent).toHaveLength(0);
    fire({ key: '33333333', simulated: true });
    await vi.waitFor(() => expect(c.status.state).toBe('shown'));
    expect(fetchFn).toHaveBeenCalledTimes(1);
  });
});
