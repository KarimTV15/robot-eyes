// Answers the robot's nowPlaying events with album covers (MEDIA_INTEGRATION.md).
// Opt-in: the lookup sends artist and album (or title) to Apple's public
// iTunes Search API - never task data. Simulated tracks from the emulator
// get a generated test pattern and are never looked up.
import type { SyncEngine } from '../sync/engine';
import {
  buildCoverMessage,
  findCoverUrl,
  loadCoverPixels,
  rgb565ToDataUrl,
  testPattern,
  type NowPlaying,
} from './artwork';

export type CoverState =
  | 'idle' // nothing playing / robot not connected
  | 'searching'
  | 'sending'
  | 'shown' // the robot has it
  | 'notFound'
  | 'disabled' // lookup switched off: the robot shows "Kein Cover verfügbar"
  | 'error'; // offline or the search failed; asked again on the next track/connection

export interface CoverStatus {
  np: NowPlaying | null;
  state: CoverState;
  /** Data URL of the cover as sent to the robot (96 x 96), if any. */
  preview: string | null;
}

const STORAGE_KEY = 'robot-tasks.covers.v1';
const CACHE_MAX = 40;

type FetchFn = (url: string) => Promise<{ ok: boolean; json(): Promise<unknown> }>;

export interface CoverDeps {
  fetchFn?: FetchFn;
  loadPixels?: (url: string) => Promise<Uint8Array>;
  toDataUrl?: (px: Uint8Array) => string;
  storage?: Pick<Storage, 'getItem' | 'setItem'> | null;
}

export class CoverController {
  private st: CoverStatus = { np: null, state: 'idle', preview: null };
  private listeners = new Set<(s: CoverStatus) => void>();
  /** key -> pixels (null = Apple has no cover). Recently used last. */
  private cache = new Map<string, Uint8Array | null>();
  private current = '';
  private enabledFlag: boolean;
  private deps: Required<Omit<CoverDeps, 'storage'>> & { storage: CoverDeps['storage'] };
  lookups = 0;

  constructor(
    private engine: SyncEngine,
    deps: CoverDeps = {},
  ) {
    const storage = deps.storage !== undefined ? deps.storage : typeof localStorage !== 'undefined' ? localStorage : null;
    this.deps = {
      fetchFn: deps.fetchFn ?? ((url) => fetch(url, { credentials: 'omit', referrerPolicy: 'no-referrer' })),
      loadPixels: deps.loadPixels ?? loadCoverPixels,
      toDataUrl: deps.toDataUrl ?? rgb565ToDataUrl,
      storage,
    };
    let on = false;
    try {
      on = storage?.getItem(STORAGE_KEY) === 'on';
    } catch {
      /* private mode */
    }
    this.enabledFlag = on;
    engine.onNowPlaying((np) => void this.handle(np, false));
  }

  get status(): CoverStatus {
    return this.st;
  }
  get enabled(): boolean {
    return this.enabledFlag;
  }
  subscribe(fn: (s: CoverStatus) => void): () => void {
    this.listeners.add(fn);
    fn(this.st);
    return () => this.listeners.delete(fn);
  }
  private set(patch: Partial<CoverStatus>): void {
    this.st = { ...this.st, ...patch };
    for (const fn of this.listeners) fn(this.st);
  }

  /** User switch. Turning it on looks up the current track at once. */
  setEnabled(on: boolean): void {
    this.enabledFlag = on;
    try {
      this.deps.storage?.setItem(STORAGE_KEY, on ? 'on' : 'off');
    } catch {
      /* ignore */
    }
    if (this.st.np) void this.handle({ ...this.st.np, needArt: true }, true);
    else this.set({});
  }

  private remember(key: string, px: Uint8Array | null): void {
    this.cache.delete(key);
    this.cache.set(key, px);
    while (this.cache.size > CACHE_MAX) this.cache.delete(this.cache.keys().next().value as string);
  }

  private async send(key: string, msg: Uint8Array, after: CoverState, preview: string | null): Promise<void> {
    if (this.current !== key) return; // the track changed meanwhile
    this.set({ state: 'sending', preview });
    try {
      await this.engine.sendCover(msg);
      if (this.current === key) this.set({ state: after });
    } catch (e) {
      if ((e as Error).message === 'superseded') return;
      if (this.current === key) this.set({ state: 'error' });
    }
  }

  private async handle(np: NowPlaying, force: boolean): Promise<void> {
    if (!np.key) {
      this.current = '';
      this.set({ np: null, state: 'idle', preview: null });
      return;
    }
    const key = np.key;
    const changed = key !== this.current;
    this.current = key;
    const cached = this.cache.get(key);
    const preview = cached ? this.deps.toDataUrl(cached) : null;
    this.set({ np, ...(changed ? { preview, state: 'idle' as CoverState } : {}) });
    if (!np.needArt && !force) {
      // The robot already holds a cover (or a "none") for this album.
      this.set({ state: cached === null ? 'notFound' : 'shown', preview });
      return;
    }
    if (np.simulated) {
      // Emulator test data: a generated pattern, never a real lookup.
      const px = testPattern(key);
      await this.send(key, buildCoverMessage(key, px), 'shown', this.deps.toDataUrl(px));
      return;
    }
    if (!this.enabledFlag) {
      this.set({ state: 'disabled', preview: null });
      await this.send(key, buildCoverMessage(key, null, 'disabled'), 'disabled', null);
      return;
    }
    if (cached !== undefined) {
      if (cached) await this.send(key, buildCoverMessage(key, cached), 'shown', preview);
      else await this.send(key, buildCoverMessage(key, null, 'notFound'), 'notFound', null);
      return;
    }
    this.set({ state: 'searching', preview: null });
    try {
      this.lookups++;
      const url = await findCoverUrl(np, this.deps.fetchFn);
      if (this.current !== key) return;
      if (!url) {
        this.remember(key, null);
        await this.send(key, buildCoverMessage(key, null, 'notFound'), 'notFound', null);
        return;
      }
      const px = await this.deps.loadPixels(url);
      this.remember(key, px);
      await this.send(key, buildCoverMessage(key, px), 'shown', this.deps.toDataUrl(px));
    } catch {
      // Offline or the search failed: tell the robot nothing (it stops waiting
      // after a while) so it asks again on the next connection.
      if (this.current === key) this.set({ state: 'error' });
    }
  }
}
