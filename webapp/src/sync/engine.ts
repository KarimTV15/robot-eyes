// App side of the sync protocol (BLE_PROTOCOL.md sections 4-8). Same logic as
// the reference implementation SimPhone (src/hardware/desktop/SimBle.cpp) that
// the C++ test suite runs against the robot; the interop tests run this file
// against the real robot code in the emulator.
import { CLIENT, FRAMING, LIMITS, PROTOCOL_NAME, PROTOCOL_VERSION } from '../protocol/generated';
import { FrameAssembler, FrameEncoder, clampFrameSize } from '../protocol/frames';
import { dueDateToMs, truncateUtf8, type Task } from '../model/task';
import type { RobotChange, RobotRecord, TaskRepository } from '../db/repository';
import { TransportError, type RobotSession } from '../ble/types';
import type { NowPlaying } from '../media/artwork';

export type SyncPhase = 'disconnected' | 'connecting' | 'connected' | 'syncing' | 'synced' | 'error';

export interface RobotStatusValue {
  link: number;
  hasSnapshot: boolean;
  storageError: boolean;
  pairing: boolean;
  pending: number;
  revision: number;
}

export interface SyncStatus {
  phase: SyncPhase;
  session: { kind: 'ble' | 'simulator'; name: string } | null;
  robot: { storeId: string; firmware: string; name: string } | null;
  lastSyncAt: number | null;
  lastError: string | null;
  /** Frames of the current message: sent / total. */
  progress: { sent: number; total: number } | null;
  robotStatus: RobotStatusValue | null;
  /** Human readable hint, e.g. about a robot change that lost a conflict. */
  notice: string | null;
  /** Tasks the robot shows when the list is longer than its limit. */
  limitedTo: number | null;
  /** What the robot reports as playing on the iPhone (AMS), if it said so. */
  nowPlaying: NowPlaying | null;
}

interface CoverJob {
  msg: Uint8Array;
  resolve: (result: string) => void;
  reject: (e: Error) => void;
}

export interface SyncOptions {
  replyTimeoutMs: number;
  attempts: number;
  debounceMs: number;
  errorRetryMs: number;
  now: () => number;
  tzOffsetMin: () => number;
}

export class ProtocolError extends Error {
  constructor(
    message: string,
    readonly code: string,
  ) {
    super(message);
  }
}

type Json = Record<string, unknown>;
const enc = new TextEncoder();
const dec = new TextDecoder();

const NACK_RETRY = new Set(['CRC', 'TIMEOUT', 'LENGTH', 'BUSY']);

export function parseStatus(v: Uint8Array): RobotStatusValue | null {
  if (v.length < LIMITS.statusSize || v[0] !== 1) return null;
  return {
    link: v[1],
    hasSnapshot: (v[2] & 1) !== 0,
    storageError: (v[2] & 2) !== 0,
    pairing: (v[2] & 4) !== 0,
    pending: v[3],
    revision: new DataView(v.buffer, v.byteOffset, v.byteLength).getUint32(4, true),
  };
}

/** Robot projection of a task (BLE_PROTOCOL.md 5.1). description/createdAt stay on the phone. */
export function robotTask(t: Task): Json {
  return {
    id: t.id,
    title: truncateUtf8(t.title, LIMITS.maxTitleBytes),
    completed: t.completed,
    priority: t.priority,
    dueDate: t.dueDate ? dueDateToMs(t.dueDate) : null,
    updatedAt: t.updatedAt,
    editedAt: t.editedAt,
    deletedAt: t.deletedAt,
  };
}

export class SyncEngine {
  private o: SyncOptions;
  private session: RobotSession | null = null;
  private listeners = new Set<(s: SyncStatus) => void>();
  private st: SyncStatus = {
    phase: 'disconnected',
    session: null,
    robot: null,
    lastSyncAt: null,
    lastError: null,
    progress: null,
    robotStatus: null,
    notice: null,
    limitedTo: null,
    nowPlaying: null,
  };
  private coverHandler: ((np: NowPlaying) => void) | null = null;
  private pendingCover: CoverJob | null = null;

  private assembler = new FrameAssembler();
  private encoder = new FrameEncoder();
  private tx = Math.floor(Math.random() * 200) + 1;
  private currentTx = 0;
  private inbox: Json[] = [];
  private wake: (() => void) | null = null;
  private frameSize: number = FRAMING.minFrameSize;

  private running = false;
  private rerun = false;
  private debounceTimer: ReturnType<typeof setTimeout> | null = null;
  private retryTimer: ReturnType<typeof setTimeout> | null = null;
  private errorStreak = 0;
  private generation = 0; // bumps on attach/detach; stale loops stop

  constructor(
    private repo: TaskRepository,
    opts: Partial<SyncOptions> = {},
  ) {
    this.o = {
      replyTimeoutMs: CLIENT.replyTimeoutMs,
      attempts: CLIENT.attempts,
      debounceMs: CLIENT.syncDebounceMs,
      errorRetryMs: CLIENT.errorRetryMs,
      now: Date.now,
      tzOffsetMin: () => -new Date().getTimezoneOffset(),
      ...opts,
    };
  }

  // ------------------------------------------------------------ status ---

  get status(): SyncStatus {
    return this.st;
  }
  get attached(): boolean {
    return this.session !== null;
  }
  subscribe(fn: (s: SyncStatus) => void): () => void {
    this.listeners.add(fn);
    fn(this.st);
    return () => this.listeners.delete(fn);
  }
  private set(patch: Partial<SyncStatus>): void {
    this.st = { ...this.st, ...patch };
    for (const fn of this.listeners) fn(this.st);
  }
  // ------------------------------------------------------------ covers ---

  /** Declares cover support (caps in hello) and receives nowPlaying events. */
  onNowPlaying(handler: ((np: NowPlaying) => void) | null): void {
    this.coverHandler = handler;
  }

  /**
   * Sends one RART cover message. Runs between to-do syncs, never during one;
   * a newer cover replaces one that has not started yet. Resolves with the
   * robot's answer: "stored", "stale" (the track changed meanwhile, kept in
   * its cache) or "none".
   */
  sendCover(msg: Uint8Array): Promise<string> {
    if (!this.session) return Promise.reject(new TransportError('not connected', 'disconnected'));
    if (this.pendingCover) this.pendingCover.reject(new Error('superseded'));
    return new Promise<string>((resolve, reject) => {
      this.pendingCover = { msg, resolve, reject };
      if (!this.running) void this.run(true);
    });
  }

  private async flushCover(gen: number): Promise<void> {
    const job = this.pendingCover;
    if (!job) return;
    this.pendingCover = null;
    try {
      const reply = await this.exchange('data', job.msg);
      if (gen !== this.generation) throw new TransportError('not connected', 'disconnected');
      if (reply.type !== 'ack') throw new ProtocolError('Der Roboter hat das Cover nicht bestätigt.', 'PROTOCOL');
      job.resolve(String(reply.art ?? 'stored'));
    } catch (e) {
      job.reject(e as Error);
      // A lost link ends the whole run; other cover errors never fail the to-do sync.
      if (e instanceof TransportError && e.code === 'disconnected') throw e;
    }
  }

  setConnecting(): void {
    if (!this.session) this.set({ phase: 'connecting', lastError: null });
  }
  setError(message: string): void {
    this.set({ phase: this.session ? 'error' : 'disconnected', lastError: message });
  }

  // ------------------------------------------------------- connection ---

  /** Takes over a fresh GATT session: identity check, subscribe, first sync. */
  async attach(session: RobotSession): Promise<void> {
    this.detach(false);
    const gen = ++this.generation;
    this.session = session;
    this.assembler.reset();
    this.frameSize = clampFrameSize(session.maxWrite ?? FRAMING.minFrameSize);
    session.onDisconnect(() => {
      if (this.session === session) this.detach(true);
    });
    this.set({ phase: 'connecting', session: { kind: session.kind, name: session.name }, lastError: null, notice: null });
    try {
      // Validate the robot's identity BEFORE any task data is sent.
      const info = JSON.parse(dec.decode(await session.readInfo())) as Json;
      if (info.p !== PROTOCOL_NAME) throw new ProtocolError('Dieses Gerät ist kein Robot-Eyes-Roboter.', 'IDENTITY');
      if (info.v !== PROTOCOL_VERSION)
        throw new ProtocolError(
          Number(info.v) > PROTOCOL_VERSION ? 'Der Roboter nutzt ein neueres Protokoll – bitte diese App aktualisieren.' : 'Die Roboter-Firmware ist zu alt – bitte aktualisieren.',
          'VERSION',
        );
      if (typeof info.storeId !== 'string' || !/^[0-9a-f]{16}$/.test(info.storeId))
        throw new ProtocolError('Der Roboter hat ungültige Geräteinformationen gesendet.', 'IDENTITY');
      if (gen !== this.generation) return;
      this.set({ robot: { storeId: info.storeId, firmware: String(info.fw ?? '?'), name: String(info.name ?? session.name) } });
      await session.subscribe(
        (f) => this.onAckFrame(f),
        (v) => this.set({ robotStatus: parseStatus(v) }),
      );
      try {
        this.set({ robotStatus: parseStatus(await session.readStatus()) });
      } catch {
        /* status is informational */
      }
      if (gen !== this.generation) return;
      this.set({ phase: 'connected' });
      this.requestSync('connect', 0);
    } catch (e) {
      if (gen !== this.generation) return;
      const err = e instanceof SyntaxError ? new ProtocolError('Der Roboter hat ungültige Geräteinformationen gesendet.', 'IDENTITY') : (e as Error);
      this.session = null;
      await session.disconnect().catch(() => undefined);
      this.set({ phase: 'error', session: null, lastError: err.message });
      throw err;
    }
  }

  /** Called on link loss or by the user. Local data is never touched. */
  detach(lost: boolean): void {
    this.generation++;
    const s = this.session;
    this.session = null;
    this.running = false;
    this.rerun = false;
    this.inbox = [];
    this.wake?.();
    if (this.debounceTimer) clearTimeout(this.debounceTimer);
    if (this.retryTimer) clearTimeout(this.retryTimer);
    this.debounceTimer = this.retryTimer = null;
    if (this.pendingCover) {
      this.pendingCover.reject(new TransportError('not connected', 'disconnected'));
      this.pendingCover = null;
    }
    if (s && !lost) void s.disconnect().catch(() => undefined);
    if (s || this.st.phase !== 'disconnected')
      this.set({
        phase: 'disconnected',
        session: null,
        progress: null,
        robotStatus: null,
        nowPlaying: null,
        lastError: lost ? 'Verbindung verloren' : null,
      });
  }

  // ------------------------------------------------------- scheduling ---

  /** Triggers: connect, foreground, local change, robot changes, retry. Debounced, never polls. */
  requestSync(_reason: string, delayMs = this.o.debounceMs): void {
    if (!this.session) return;
    if (this.running) {
      this.rerun = true;
      return;
    }
    if (this.debounceTimer) clearTimeout(this.debounceTimer);
    this.debounceTimer = setTimeout(() => {
      this.debounceTimer = null;
      void this.run();
    }, delayMs);
  }

  /** One full sync cycle; repeats while new changes arrived meanwhile. */
  async run(coverOnly = false): Promise<boolean> {
    if (!this.session) return false;
    if (this.running) {
      if (!coverOnly) this.rerun = true; // never lose a sync request
      return false;
    }
    const gen = this.generation;
    this.running = true;
    let ok = coverOnly;
    let doSync = !coverOnly;
    try {
      for (;;) {
        this.rerun = false;
        if (doSync) {
          this.set({ phase: 'syncing', lastError: null });
          await this.cycle(gen);
          if (gen !== this.generation) return false;
          this.errorStreak = 0;
          this.set({ phase: 'synced', lastSyncAt: this.o.now(), progress: null });
          ok = true;
        }
        // A cover goes out after the to-do list (tasks have priority).
        await this.flushCover(gen);
        if (gen !== this.generation) return false;
        if (!this.session) break;
        if (this.rerun) doSync = true;
        else if (this.pendingCover) doSync = false;
        else break;
      }
    } catch (e) {
      if (gen !== this.generation) return false;
      ok = false;
      const err = e as Error;
      if (err instanceof TransportError && err.code === 'disconnected') {
        this.detach(true);
        return false;
      }
      this.errorStreak++;
      this.set({ phase: 'error', lastError: err.message, progress: null });
      // Back off: 3 s, 6 s, 12 s ... max 60 s. The data stays local; nothing is lost.
      const delay = Math.min(60_000, this.o.errorRetryMs * 2 ** Math.min(this.errorStreak - 1, 5));
      this.retryTimer = setTimeout(() => {
        this.retryTimer = null;
        this.requestSync('retry', 0);
      }, delay);
    } finally {
      if (gen === this.generation) this.running = false;
    }
    if (ok) void this.repo.compactTombstones().catch(() => undefined);
    return ok;
  }

  private async cycle(gen: number): Promise<void> {
    const meta = await this.repo.syncMeta();
    const hello = await this.exchange('command', {
      type: 'hello',
      v: PROTOCOL_VERSION,
      time: this.o.now(),
      tzOffsetMin: this.o.tzOffsetMin(),
      clientId: meta.clientId,
      ...(this.coverHandler ? { caps: ['artwork'] } : {}),
    });
    if (hello.type !== 'hello') throw new ProtocolError('Unerwartete Antwort vom Roboter.', 'PROTOCOL');
    const storeId = String(hello.storeId ?? '');
    if (typeof hello.frame === 'number') this.frameSize = clampFrameSize(Math.min(hello.frame, this.session?.maxWrite ?? Infinity));

    let rec = await this.repo.robot(storeId);
    if (!rec) {
      // New robot, or one whose storage was wiped: no ack record -> snapshot.
      rec = {
        storeId,
        name: this.st.robot?.name ?? 'Robot Eyes',
        firmware: this.st.robot?.firmware ?? '?',
        simulator: this.session?.kind === 'simulator',
        ackedRevision: -1,
        robotSyncId: '',
        lastSyncAt: null,
      };
    }
    const robotSyncId = String(hello.syncId ?? '');
    const robotRevision = Number(hello.revision ?? 0);
    const pending = Number(hello.pending ?? 0);

    if (pending > 0) await this.pullRobotChanges(gen);
    if (gen !== this.generation) return;

    // Delta only if the robot holds exactly what we know it acknowledged.
    const meta2 = await this.repo.syncMeta();
    const all = await this.repo.all();
    const live = all.filter((t) => t.deletedAt === null);
    const overLimit = live.length > LIMITS.maxTasks;
    const canDelta = !overLimit && rec.ackedRevision >= 0 && robotSyncId === meta2.syncId && robotRevision === rec.ackedRevision;
    let sentRevision = meta2.revision;
    let reply: Json;
    try {
      reply = await this.exchange('data', canDelta ? this.buildDelta(all, meta2.syncId, rec.ackedRevision, sentRevision) : this.buildSnapshot(live, meta2.syncId, sentRevision));
    } catch (e) {
      if (!(e instanceof ProtocolError) || e.code !== 'BASE_MISMATCH') throw e;
      reply = await this.exchange('data', this.buildSnapshot(live, meta2.syncId, sentRevision));
    }
    if (reply.type !== 'ack' || Number(reply.revision) !== sentRevision)
      throw new ProtocolError('Der Roboter hat einen anderen Listenstand bestätigt.', 'PROTOCOL');
    // Only now is the robot known to hold this revision.
    await this.repo.saveRobot({
      ...rec,
      name: this.st.robot?.name ?? rec.name,
      firmware: this.st.robot?.firmware ?? rec.firmware,
      simulator: this.session?.kind === 'simulator',
      ackedRevision: sentRevision,
      robotSyncId: meta2.syncId,
      lastSyncAt: this.o.now(),
    });
    this.set({ limitedTo: overLimit ? LIMITS.maxTasks : null });
    // Changes made while we were sending: go again.
    const after = await this.repo.syncMeta();
    if (after.revision !== sentRevision) this.rerun = true;
    sentRevision = after.revision;
  }

  private async pullRobotChanges(gen: number): Promise<void> {
    const reply = await this.exchange('command', { type: 'getChanges' });
    if (reply.type !== 'changes' || !Array.isArray(reply.changes)) throw new ProtocolError('Ungültige Änderungsliste vom Roboter.', 'PROTOCOL');
    const changes: RobotChange[] = [];
    for (const c of reply.changes as Json[]) {
      if (
        typeof c?.seq === 'number' &&
        typeof c.id === 'string' &&
        typeof c.completed === 'boolean' &&
        typeof c.changedAt === 'number' &&
        typeof c.baseEditedAt === 'number'
      )
        changes.push({ seq: c.seq, id: c.id, completed: c.completed, changedAt: c.changedAt, baseEditedAt: c.baseEditedAt });
    }
    if (changes.length === 0 || gen !== this.generation) return;
    const results = await this.repo.applyRobotChanges(changes); // persisted before we confirm
    const rejected = results.filter((r) => !r.applied);
    if (rejected.length)
      this.set({
        notice:
          rejected.length === 1
            ? `„${rejected[0].title ?? 'Eine Aufgabe'}“ wurde hier inzwischen geändert – diese Version bleibt.`
            : `${rejected.length} Änderungen vom Roboter überschneiden sich mit Änderungen hier – diese Version bleibt.`,
      });
    const upTo = Math.max(...changes.map((c) => c.seq));
    const ack = await this.exchange('command', { type: 'changesAck', upTo, results: results.map((r) => ({ seq: r.seq, applied: r.applied })) });
    if (ack.type !== 'ack') throw new ProtocolError('Der Roboter hat die Änderungsliste nicht bestätigt.', 'PROTOCOL');
  }

  private buildSnapshot(live: Task[], syncId: string, revision: number): Json {
    // Active tasks first, then the most recently completed, up to the robot's limit.
    const ordered = [
      ...live.filter((t) => !t.completed).sort((a, b) => a.createdAt - b.createdAt),
      ...live.filter((t) => t.completed).sort((a, b) => (b.completedAt ?? 0) - (a.completedAt ?? 0)),
    ];
    let n = Math.min(ordered.length, LIMITS.maxTasks);
    for (;;) {
      const msg = { type: 'snapshot', syncId, revision, tasks: ordered.slice(0, n).map(robotTask) };
      if (enc.encode(JSON.stringify(msg)).length <= FRAMING.maxMessageSize || n === 0) return msg;
      n = Math.floor(n * 0.9);
    }
  }

  private buildDelta(all: Task[], syncId: string, base: number, revision: number): Json {
    const changed = all.filter((t) => t.revision > base);
    return {
      type: 'delta',
      syncId,
      baseRevision: base,
      revision,
      upserts: changed.filter((t) => t.deletedAt === null).map(robotTask),
      deletes: changed.filter((t) => t.deletedAt !== null).map((t) => t.id),
    };
  }

  // -------------------------------------------------- message transport ---

  private nextTx(): number {
    this.tx = (this.tx % 255) + 1;
    return this.tx;
  }

  private onAckFrame(frame: Uint8Array): void {
    const r = this.assembler.feed(frame, this.o.now());
    if (r !== 'complete') return;
    let msg: Json;
    try {
      msg = JSON.parse(dec.decode(this.assembler.message())) as Json;
    } catch {
      return; // CRC was fine but JSON is not: ignore, the reply timeout recovers
    }
    if (msg.type === 'changesAvailable') {
      this.requestSync('robot-changes', 0);
      return;
    }
    if (msg.type === 'nowPlaying') {
      const key = typeof msg.key === 'string' && /^[0-9a-f]{8}$/.test(msg.key) ? msg.key : '';
      const np: NowPlaying = {
        key,
        title: key ? String(msg.title ?? '') : '',
        artist: key ? String(msg.artist ?? '') : '',
        album: key ? String(msg.album ?? '') : '',
        simulated: msg.simulated === true,
        needArt: key !== '' && msg.needArt === true,
      };
      this.set({ nowPlaying: key ? np : null });
      this.coverHandler?.(np);
      return;
    }
    if (msg.tx !== this.currentTx) return; // late reply to an older message
    this.inbox.push(msg);
    this.wake?.();
  }

  private waitReply(timeoutMs: number): Promise<Json | null> {
    const ready = this.inbox.shift();
    if (ready) return Promise.resolve(ready);
    return new Promise((resolve) => {
      const timer = setTimeout(() => {
        this.wake = null;
        resolve(null);
      }, timeoutMs);
      this.wake = () => {
        clearTimeout(timer);
        this.wake = null;
        resolve(this.inbox.shift() ?? null);
      };
    });
  }

  /** Sends one message (framed, with retries) and returns the robot's reply. */
  private async exchange(channel: 'command' | 'data', body: Json | Uint8Array): Promise<Json> {
    const session = this.session;
    if (!session) throw new TransportError('not connected', 'disconnected');
    const gen = this.generation;
    const binary = body instanceof Uint8Array;
    const bytes = binary ? body : enc.encode(JSON.stringify(body));
    if (bytes.length > FRAMING.maxMessageSize) throw new ProtocolError('Nachricht zu groß für den Roboter.', 'TOO_LARGE');
    const tx = this.nextTx();
    this.currentTx = tx;
    this.inbox = [];
    this.encoder.begin(bytes, tx, this.frameSize);
    let attempts = 1;
    const showProgress = channel === 'data' && !binary && this.encoder.frameCount > 1; // covers: no to-do progress

    for (;;) {
      // Send the remaining frames (write with response keeps them in order).
      while (this.encoder.active) {
        const early = this.inbox.find((m) => m.type === 'nack');
        if (early) break; // e.g. SEQ resume or CRC: handled below
        const frame = this.encoder.next();
        if (!frame) break;
        await session.write(channel, frame);
        if (gen !== this.generation) throw new TransportError('not connected', 'disconnected');
        if (showProgress) this.set({ progress: { sent: this.encoder.sentFrames, total: this.encoder.frameCount } });
      }
      const reply = await this.waitReply(this.o.replyTimeoutMs);
      if (gen !== this.generation) throw new TransportError('not connected', 'disconnected');
      if (!reply) {
        if (++attempts > this.o.attempts) throw new ProtocolError('Der Roboter antwortet nicht.', 'TIMEOUT');
        this.encoder.begin(bytes, tx, this.frameSize); // same tx: duplicates are detected
        continue;
      }
      if (reply.type !== 'nack') return reply;
      const code = String(reply.code ?? '');
      if (code === 'SEQ' && typeof reply.resume === 'number' && reply.resume >= 0) {
        this.encoder.seek(reply.resume);
        continue;
      }
      if (NACK_RETRY.has(code) && attempts < this.o.attempts) {
        attempts++;
        this.encoder.begin(bytes, tx, this.frameSize);
        continue;
      }
      throw new ProtocolError(nackMessage(code), code);
    }
  }
}

export function nackMessage(code: string): string {
  switch (code) {
    case 'STORAGE':
      return 'Der Roboter konnte die Liste nicht speichern (die vorherige Liste bleibt erhalten).';
    case 'TOO_MANY_TASKS':
      return 'Zu viele Aufgaben für den Roboter.';
    case 'VERSION':
      return 'Der Roboter nutzt eine andere Protokollversion.';
    case 'BASE_MISMATCH':
      return 'Der Roboter hatte einen anderen Stand.';
    case 'CRC':
    case 'LENGTH':
    case 'TIMEOUT':
    case 'SEQ':
      return 'Die Übertragung wurde wiederholt beschädigt.';
    default:
      return `Der Roboter hat die Daten abgelehnt (${code || 'unbekannt'}).`;
  }
}

export type { RobotRecord };
