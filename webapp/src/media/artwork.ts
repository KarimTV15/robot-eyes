// Album covers for the robot (MEDIA_INTEGRATION.md, BLE_PROTOCOL.md 14).
//
// The robot learns what plays from the iPhone's Apple Media Service (AMS):
// title, artist, album - but AMS has no artwork. The robot forwards these
// texts to this app (nowPlaying event); the app looks the album up in
// Apple's public iTunes Search API (only if the user switched it on: the
// search sends artist and album to Apple), crops and scales the cover to
// 96 x 96 RGB565 and sends it back. Nothing here invents a cover: if none is
// found, the robot is told so and shows "Kein Cover verfügbar".
import { ARTWORK } from '../protocol/generated';

export interface NowPlaying {
  key: string; // 8 hex chars, '' = nothing playing
  title: string;
  artist: string;
  album: string;
  simulated: boolean; // emulator test data - never looked up
  needArt: boolean; // the robot has no cover for this key yet
}

export type CoverReason = 'disabled' | 'notFound' | 'error';

/** FNV-1a over UTF-8 artist + "\n" + (album or title), ASCII lower-cased. Same as the robot (Artwork.cpp). */
export function artworkKey(artist: string, album: string, title: string): string {
  if (!artist && !album && !title) return '';
  let h = 0x811c9dc5;
  const mix = (s: string) => {
    for (let c of new TextEncoder().encode(s)) {
      if (c >= 65 && c <= 90) c += 32;
      h ^= c;
      h = Math.imul(h, 0x01000193) >>> 0;
    }
  };
  mix(artist);
  h ^= 0x0a;
  h = Math.imul(h, 0x01000193) >>> 0;
  mix(album || title);
  if (h === 0) h = 1;
  return h.toString(16).padStart(8, '0');
}

// ------------------------------------------------------------ message ---

const REASON_BYTE: Record<CoverReason, number> = {
  disabled: ARTWORK.reasonDisabled,
  notFound: ARTWORK.reasonNotFound,
  error: ARTWORK.reasonError,
};

/** The binary RART message: header + size*size RGB565 (little endian), or "no cover". */
export function buildCoverMessage(key: string, pixels: Uint8Array | null, reason: CoverReason = 'notFound'): Uint8Array {
  if (!/^[0-9a-f]{8}$/.test(key)) throw new Error('invalid cover key');
  const n = ARTWORK.size;
  if (pixels && pixels.length !== n * n * 2) throw new Error('cover has the wrong size');
  const msg = new Uint8Array(ARTWORK.headerSize + (pixels ? pixels.length : 0));
  msg.set(new TextEncoder().encode(ARTWORK.magic), 0);
  msg[4] = ARTWORK.version;
  msg[5] = pixels ? ARTWORK.formatRgb565 : ARTWORK.formatNone;
  msg[6] = pixels ? n : REASON_BYTE[reason];
  msg[7] = pixels ? n : 0;
  msg.set(new TextEncoder().encode(key), 8);
  if (pixels) msg.set(pixels, ARTWORK.headerSize);
  return msg;
}

/** RGBA (canvas ImageData) -> RGB565 little endian. */
export function rgbaToRgb565(rgba: Uint8ClampedArray | Uint8Array): Uint8Array {
  const out = new Uint8Array((rgba.length / 4) * 2);
  for (let i = 0, o = 0; i < rgba.length; i += 4, o += 2) {
    const v = ((rgba[i] & 0xf8) << 8) | ((rgba[i + 1] & 0xfc) << 3) | (rgba[i + 2] >> 3);
    out[o] = v & 0xff;
    out[o + 1] = v >> 8;
  }
  return out;
}

/** Largest centred square of a w x h image (covers are usually square already). */
export function centerSquare(w: number, h: number): { sx: number; sy: number; side: number } {
  const side = Math.min(w, h);
  return { sx: Math.floor((w - side) / 2), sy: Math.floor((h - side) / 2), side };
}

/** Generated test pattern for simulated tracks (emulator). Clearly not a cover. */
export function testPattern(key: string): Uint8Array {
  const n = ARTWORK.size;
  const k = parseInt(key, 16) >>> 0;
  const rgba = new Uint8Array(n * n * 4);
  for (let y = 0; y < n; y++)
    for (let x = 0; x < n; x++) {
      let r: number, g: number, b: number;
      if (x < 3 || y < 3 || x >= n - 3 || y >= n - 3) r = g = b = 230;
      else if (x >= n / 2 - 12 && x < n / 2 + 12 && y >= n / 2 - 12 && y < n / 2 + 12)
        r = g = b = ((Math.floor(x / 6) + Math.floor(y / 6)) & 1) ? 255 : 20;
      else {
        const t = Math.floor(((x + y) * 255) / (2 * n));
        r = Math.floor(((k & 0xff) * (255 - t) + 40 * t) / 255);
        g = Math.floor((((k >> 8) & 0xff) * (255 - t) + 120 * t) / 255);
        b = Math.floor((((k >> 16) & 0xff) * (255 - t) + 230 * t) / 255);
      }
      const i = (y * n + x) * 4;
      rgba[i] = r;
      rgba[i + 1] = g;
      rgba[i + 2] = b;
      rgba[i + 3] = 255;
    }
  return rgbaToRgb565(rgba);
}

// ------------------------------------------------------------- lookup ---

type FetchFn = (url: string) => Promise<{ ok: boolean; json(): Promise<unknown> }>;

interface ItunesResult {
  artistName?: string;
  collectionName?: string;
  trackName?: string;
  artworkUrl100?: string;
}

function norm(s: string): string {
  return s
    .toLowerCase()
    .normalize('NFKD')
    .replace(/[̀-ͯ]/g, '')
    .replace(/\s*[([].*?[)\]]\s*/g, ' ') // "(Remastered)", "[Deluxe]"
    .replace(/[^a-z0-9]+/g, ' ')
    .trim();
}

/** Country of the store to search (the user's region), default US. */
export function storeCountry(lang = typeof navigator !== 'undefined' ? navigator.language : ''): string {
  const m = /[-_]([A-Za-z]{2})$/.exec(lang);
  return m ? m[1].toUpperCase() : 'US';
}

/**
 * Finds the cover URL in Apple's public catalogue. Returns null when no
 * result matches the artist (a wrong cover is worse than none).
 */
export async function findCoverUrl(np: Pick<NowPlaying, 'artist' | 'album' | 'title'>, fetchFn: FetchFn, country = storeCountry()): Promise<string | null> {
  const byAlbum = !!np.album;
  const term = `${np.artist} ${byAlbum ? np.album : np.title}`.trim();
  if (!term) return null;
  const url = `https://itunes.apple.com/search?media=music&entity=${byAlbum ? 'album' : 'song'}&limit=10&country=${country}&term=${encodeURIComponent(term)}`;
  const res = await fetchFn(url);
  if (!res.ok) throw new Error('search failed');
  const data = (await res.json()) as { results?: ItunesResult[] };
  const wantArtist = norm(np.artist);
  const wantName = norm(byAlbum ? np.album : np.title);
  let best: { score: number; url: string } | null = null;
  for (const r of data.results ?? []) {
    if (!r.artworkUrl100) continue;
    const artist = norm(r.artistName ?? '');
    const name = norm((byAlbum ? r.collectionName : r.trackName) ?? '');
    let score = 0;
    if (wantArtist && artist === wantArtist) score += 4;
    else if (wantArtist && (artist.includes(wantArtist) || wantArtist.includes(artist))) score += 2;
    else if (wantArtist) continue; // another artist: never
    if (name === wantName) score += 4;
    else if (name.startsWith(wantName) || wantName.startsWith(name)) score += 2;
    else if (name.includes(wantName)) score += 1;
    else continue;
    if (!best || score > best.score) best = { score, url: r.artworkUrl100 };
  }
  // Ask the image server for 192 x 192 (it scales on request).
  return best ? best.url.replace(/\/\d+x\d+bb\.(jpg|png)$/, '/192x192bb.$1') : null;
}

/** Loads an image URL and returns the cover as RGB565 (browser only). */
export async function loadCoverPixels(url: string): Promise<Uint8Array> {
  const img = new Image();
  img.crossOrigin = 'anonymous'; // the image server sends CORS headers; needed to read pixels
  img.decoding = 'async';
  await new Promise<void>((resolve, reject) => {
    img.onload = () => resolve();
    img.onerror = () => reject(new Error('image failed'));
    img.src = url;
  });
  const n = ARTWORK.size;
  const canvas = document.createElement('canvas');
  canvas.width = n;
  canvas.height = n;
  const ctx = canvas.getContext('2d', { willReadFrequently: true });
  if (!ctx) throw new Error('no canvas');
  ctx.imageSmoothingEnabled = true;
  ctx.imageSmoothingQuality = 'high';
  const { sx, sy, side } = centerSquare(img.naturalWidth, img.naturalHeight);
  ctx.drawImage(img, sx, sy, side, side, 0, 0, n, n);
  return rgbaToRgb565(ctx.getImageData(0, 0, n, n).data);
}

/** RGB565 -> data URL, for the preview in the app. */
export function rgb565ToDataUrl(px: Uint8Array): string {
  if (typeof document === 'undefined') return '';
  const n = ARTWORK.size;
  const canvas = document.createElement('canvas');
  canvas.width = n;
  canvas.height = n;
  const ctx = canvas.getContext('2d');
  if (!ctx) return '';
  const img = ctx.createImageData(n, n);
  for (let i = 0, o = 0; i < px.length; i += 2, o += 4) {
    const v = px[i] | (px[i + 1] << 8);
    img.data[o] = ((v >> 11) & 0x1f) * 255 / 31;
    img.data[o + 1] = ((v >> 5) & 0x3f) * 255 / 63;
    img.data[o + 2] = (v & 0x1f) * 255 / 31;
    img.data[o + 3] = 255;
  }
  ctx.putImageData(img, 0, 0);
  return canvas.toDataURL();
}
