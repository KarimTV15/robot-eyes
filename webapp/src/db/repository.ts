// Local-first task storage in IndexedDB. Every change runs in one IndexedDB
// transaction together with the revision counter, so a crash can never leave
// a task change without its revision (delta sync depends on it).
import { openDb, reqToPromise, txDone } from './idb';
import {
  newId,
  normalizeTask,
  validateInput,
  ValidationError,
  type Task,
  type TaskInput,
} from '../model/task';

export const DB_NAME = 'robot-tasks';
/**
 * Schema history:
 *  1  'tasks' store only (task records without sync fields)
 *  2  + 'meta' (revision counter, syncId, clientId), + 'robots' (per robot:
 *     acknowledged revision), tasks normalized and given revisions
 */
export const DB_VERSION = 2;
export const TOMBSTONE_MIN_AGE_MS = 30 * 86_400_000;

export interface SyncMeta {
  key: 'sync';
  /** Random id of this task database; a new install gets a new one (-> snapshot). */
  syncId: string;
  /** Monotonic change counter. */
  revision: number;
  /** Random id of this app install, sent in hello. */
  clientId: string;
}

export interface RobotRecord {
  storeId: string;
  name: string;
  firmware: string;
  simulator: boolean;
  /** Revision the robot confirmed with an ack (BLE_PROTOCOL.md section 6). */
  ackedRevision: number;
  /** Our syncId at that ack. */
  robotSyncId: string;
  lastSyncAt: number | null;
}

export interface RobotChange {
  seq: number;
  id: string;
  completed: boolean;
  changedAt: number;
  baseEditedAt: number;
}

export interface ChangeResult {
  seq: number;
  applied: boolean;
  title?: string;
}

/** 'tasks': task data changed (-> sync). 'robots': only sync bookkeeping changed. */
export type ChangeKind = 'tasks' | 'robots';
type Listener = (kind: ChangeKind) => void;

export class TaskRepository {
  private listeners = new Set<Listener>();
  private channel: BroadcastChannel | null = null;

  private constructor(
    private db: IDBDatabase,
    private now: () => number,
  ) {
    if (typeof BroadcastChannel !== 'undefined') {
      // Other tabs of the app changed data -> refresh.
      this.channel = new BroadcastChannel(`${db.name}-changes`);
      this.channel.onmessage = (e: MessageEvent) => this.emit(e.data === 'robots' ? 'robots' : 'tasks', false);
    }
    db.onversionchange = () => db.close();
  }

  static async open(opts: { name?: string; factory?: IDBFactory; now?: () => number } = {}): Promise<TaskRepository> {
    const now = opts.now ?? Date.now;
    const db = await openDb(opts.name ?? DB_NAME, DB_VERSION, (d, oldVersion, tx) => migrate(d, oldVersion, tx, now()), opts.factory);
    const repo = new TaskRepository(db, now);
    await repo.ensureMeta();
    return repo;
  }

  close(): void {
    this.channel?.close();
    this.db.close();
  }

  subscribe(fn: Listener): () => void {
    this.listeners.add(fn);
    return () => this.listeners.delete(fn);
  }

  private emit(kind: ChangeKind, broadcast = true): void {
    for (const fn of this.listeners) fn(kind);
    if (broadcast) this.channel?.postMessage(kind);
  }

  private async ensureMeta(): Promise<void> {
    const tx = this.db.transaction('meta', 'readwrite');
    const store = tx.objectStore('meta');
    const meta = (await reqToPromise(store.get('sync'))) as SyncMeta | undefined;
    if (!meta || typeof meta.syncId !== 'string' || !Number.isInteger(meta.revision)) {
      store.put({ key: 'sync', syncId: newId(), revision: meta?.revision ?? 0, clientId: newId() } satisfies SyncMeta);
    }
    await txDone(tx);
  }

  // ------------------------------------------------------------- reads ---

  /** All tasks including tombstones, validated. */
  async all(): Promise<Task[]> {
    const tx = this.db.transaction('tasks', 'readonly');
    const raw = await reqToPromise(tx.objectStore('tasks').getAll());
    const now = this.now();
    return raw.map((r) => normalizeTask(r, now)).filter((t): t is Task => t !== null);
  }

  async get(id: string): Promise<Task | undefined> {
    const tx = this.db.transaction('tasks', 'readonly');
    const raw = await reqToPromise(tx.objectStore('tasks').get(id));
    return normalizeTask(raw, this.now()) ?? undefined;
  }

  async syncMeta(): Promise<SyncMeta> {
    const tx = this.db.transaction('meta', 'readonly');
    return (await reqToPromise(tx.objectStore('meta').get('sync'))) as SyncMeta;
  }

  async robots(): Promise<RobotRecord[]> {
    const tx = this.db.transaction('robots', 'readonly');
    return (await reqToPromise(tx.objectStore('robots').getAll())) as RobotRecord[];
  }

  async robot(storeId: string): Promise<RobotRecord | undefined> {
    const tx = this.db.transaction('robots', 'readonly');
    return (await reqToPromise(tx.objectStore('robots').get(storeId))) as RobotRecord | undefined;
  }

  // ------------------------------------------------------------ writes ---

  /** Runs fn inside one read-write transaction over tasks + meta; bump() advances the revision. */
  private async mutate<T>(fn: (tasks: IDBObjectStore, bump: () => number, now: number) => Promise<T>): Promise<T> {
    const tx = this.db.transaction(['tasks', 'meta'], 'readwrite');
    const done = txDone(tx);
    const metaStore = tx.objectStore('meta');
    const meta = (await reqToPromise(metaStore.get('sync'))) as SyncMeta;
    let revision = meta.revision;
    let bumped = false;
    const bump = () => {
      bumped = true;
      return ++revision;
    };
    let result: T;
    try {
      result = await fn(tx.objectStore('tasks'), bump, this.now());
      if (bumped) metaStore.put({ ...meta, revision });
    } catch (e) {
      try {
        tx.abort();
      } catch {
        /* already finished */
      }
      await done.catch(() => undefined);
      throw e;
    }
    await done;
    if (bumped) this.emit('tasks');
    return result;
  }

  private static async load(store: IDBObjectStore, id: string, now: number): Promise<Task> {
    const t = normalizeTask(await reqToPromise(store.get(id)), now);
    if (!t || t.deletedAt !== null) throw new ValidationError('Diese Aufgabe existiert nicht mehr.');
    return t;
  }

  async create(input: TaskInput): Promise<Task> {
    const v = validateInput(input);
    return this.mutate(async (tasks, bump, now) => {
      const t: Task = {
        id: newId(),
        ...v,
        completed: false,
        createdAt: now,
        updatedAt: now,
        editedAt: now,
        completedAt: null,
        deletedAt: null,
        revision: bump(),
      };
      tasks.put(t);
      return t;
    });
  }

  async update(id: string, input: TaskInput): Promise<Task> {
    const v = validateInput(input);
    return this.mutate(async (tasks, bump, now) => {
      const old = await TaskRepository.load(tasks, id, now);
      const t: Task = { ...old, ...v, updatedAt: Math.max(now, old.updatedAt + 1), revision: bump() };
      t.editedAt = t.updatedAt;
      tasks.put(t);
      return t;
    });
  }

  async setCompleted(id: string, completed: boolean): Promise<Task> {
    return this.mutate(async (tasks, bump, now) => {
      const old = await TaskRepository.load(tasks, id, now);
      if (old.completed === completed) return old;
      const at = Math.max(now, old.updatedAt + 1);
      const t: Task = { ...old, completed, completedAt: completed ? at : null, updatedAt: at, editedAt: at, revision: bump() };
      tasks.put(t);
      return t;
    });
  }

  /** Soft delete (tombstone), so robots learn about the deletion. */
  async remove(id: string): Promise<void> {
    await this.mutate(async (tasks, bump, now) => {
      const old = await TaskRepository.load(tasks, id, now);
      const at = Math.max(now, old.updatedAt + 1);
      tasks.put({ ...old, deletedAt: at, updatedAt: at, editedAt: at, revision: bump() } satisfies Task);
    });
  }

  /** Undo of remove(). */
  async restore(id: string): Promise<Task> {
    return this.mutate(async (tasks, bump, now) => {
      const old = normalizeTask(await reqToPromise(tasks.get(id)), now);
      if (!old) throw new ValidationError('Diese Aufgabe existiert nicht mehr.');
      const at = Math.max(now, old.updatedAt + 1);
      const t: Task = { ...old, deletedAt: null, updatedAt: at, editedAt: at, revision: bump() };
      tasks.put(t);
      return t;
    });
  }

  async removeCompleted(): Promise<number> {
    return this.mutate(async (tasks, bump, now) => {
      const raw = await reqToPromise(tasks.getAll());
      let n = 0;
      for (const r of raw) {
        const t = normalizeTask(r, now);
        if (!t || t.deletedAt !== null || !t.completed) continue;
        const at = Math.max(now, t.updatedAt + 1);
        tasks.put({ ...t, deletedAt: at, updatedAt: at, editedAt: at, revision: bump() } satisfies Task);
        n++;
      }
      return n;
    });
  }

  /**
   * Applies completion toggles made on a robot (BLE_PROTOCOL.md section 8):
   * accepted only if the task was not edited here since the robot saw it.
   * Rejected changes still bump the task's revision so the next delta
   * corrects the robot. One transaction: all or nothing.
   */
  async applyRobotChanges(changes: RobotChange[]): Promise<ChangeResult[]> {
    return this.mutate(async (tasks, bump, now) => {
      const results: ChangeResult[] = [];
      for (const c of changes) {
        const t = normalizeTask(await reqToPromise(tasks.get(c.id)), now);
        if (t && t.deletedAt === null && t.editedAt === c.baseEditedAt) {
          const at = Math.max(now, c.changedAt, t.updatedAt + 1);
          tasks.put({ ...t, completed: c.completed, completedAt: c.completed ? at : null, updatedAt: at, revision: bump() } satisfies Task);
          results.push({ seq: c.seq, applied: true, title: t.title });
        } else {
          if (t) tasks.put({ ...t, revision: bump() } satisfies Task);
          results.push({ seq: c.seq, applied: false, title: t?.title });
        }
      }
      return results;
    });
  }

  async saveRobot(r: RobotRecord): Promise<void> {
    const tx = this.db.transaction('robots', 'readwrite');
    tx.objectStore('robots').put(r);
    await txDone(tx);
    this.emit('robots');
  }

  async forgetRobot(storeId: string): Promise<void> {
    const tx = this.db.transaction('robots', 'readwrite');
    tx.objectStore('robots').delete(storeId);
    await txDone(tx);
    this.emit('robots');
  }

  /** Drops tombstones every known robot has confirmed and that are old enough. */
  async compactTombstones(): Promise<number> {
    const robots = await this.robots();
    const minAcked = robots.length ? Math.min(...robots.map((r) => r.ackedRevision)) : Infinity;
    const tx = this.db.transaction('tasks', 'readwrite');
    const store = tx.objectStore('tasks');
    const raw = await reqToPromise(store.getAll());
    const now = this.now();
    let n = 0;
    for (const r of raw) {
      const t = normalizeTask(r, now);
      if (!t) continue;
      if (t.deletedAt !== null && t.revision <= minAcked && now - t.deletedAt > TOMBSTONE_MIN_AGE_MS) {
        store.delete(t.id);
        n++;
      }
    }
    await txDone(tx);
    return n;
  }

  /** Storage numbers for the settings screen. */
  async stats(): Promise<{ tasks: number; tombstones: number; revision: number }> {
    const all = await this.all();
    const meta = await this.syncMeta();
    return { tasks: all.filter((t) => t.deletedAt === null).length, tombstones: all.filter((t) => t.deletedAt !== null).length, revision: meta.revision };
  }
}

function migrate(db: IDBDatabase, oldVersion: number, tx: IDBTransaction, now: number): void {
  if (oldVersion < 1) db.createObjectStore('tasks', { keyPath: 'id' });
  if (oldVersion < 2) {
    db.createObjectStore('meta', { keyPath: 'key' });
    db.createObjectStore('robots', { keyPath: 'storeId' });
    // Normalize existing records and give each one a revision.
    const tasks = tx.objectStore('tasks');
    let revision = 0;
    const cursorReq = tasks.openCursor();
    cursorReq.onsuccess = () => {
      const cursor = cursorReq.result;
      if (!cursor) {
        tx.objectStore('meta').put({ key: 'sync', syncId: newId(), revision, clientId: newId() } satisfies SyncMeta);
        return;
      }
      const t = normalizeTask(cursor.value, now);
      if (t) cursor.update({ ...t, revision: ++revision });
      else cursor.delete(); // unreadable record: nothing to salvage
      cursor.continue();
    };
  }
}
