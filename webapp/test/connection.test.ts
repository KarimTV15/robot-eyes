// Connection state machine of the web app: the six German states, reconnect
// with backoff after a lost link, no duplicate connections. Fake connector
// and engine - the protocol itself is covered by interop.test.ts.
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { BACKOFF_MS, ConnectionManager, LOST_SHOW_MS } from '../src/sync/connection';
import type { Connector, RobotSession } from '../src/ble/types';
import type { SyncEngine, SyncStatus } from '../src/sync/engine';
import type { TaskRepository } from '../src/db/repository';
import { CONNECTION_TEXT, syncLabel } from '../src/ui/syncLabel';

class FakeSession implements RobotSession {
  readonly kind = 'ble' as const;
  readonly name = 'Robot Eyes';
  readonly deviceId = 'dev-1';
  readonly maxWrite = 244;
  connected = true;
  private cbs: (() => void)[] = [];
  readInfo = async () => new Uint8Array();
  readStatus = async () => new Uint8Array();
  write = async () => {};
  subscribe = async () => {};
  onDisconnect(cb: () => void) {
    this.cbs.push(cb);
  }
  async disconnect() {
    this.drop();
  }
  drop() {
    this.connected = false;
    for (const cb of this.cbs) cb();
  }
}

class FakeConnector implements Connector {
  readonly kind = 'ble' as const;
  readonly label = 'Bluetooth';
  inRange = true;
  picks = 0;
  reconnects: number[] = [];
  sessions: FakeSession[] = [];
  availability = async () => ({ ok: true }) as const;
  async pickAndConnect() {
    this.picks++;
    await Promise.resolve();
    const s = new FakeSession();
    this.sessions.push(s);
    return s;
  }
  async reconnect(): Promise<RobotSession | null> {
    this.reconnects.push(Date.now());
    if (!this.inRange) throw new Error('Roboter nicht gefunden.');
    const s = new FakeSession();
    this.sessions.push(s);
    return s;
  }
}

function fakeEngine() {
  const status: SyncStatus = {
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
  } as SyncStatus;
  const engine = {
    attached: false,
    status,
    syncs: 0,
    setConnecting() {
      status.phase = 'connecting';
    },
    setError(msg: string) {
      status.phase = 'error';
      status.lastError = msg;
    },
    detach() {
      engine.attached = false;
      status.phase = 'disconnected';
      status.session = null;
    },
    async attach(s: RobotSession) {
      engine.attached = true;
      status.phase = 'synced';
      status.session = { kind: s.kind, name: s.name };
      engine.syncs++;
      s.onDisconnect(() => engine.detach());
    },
    requestSync() {},
  };
  return engine;
}

describe('ConnectionManager', () => {
  beforeEach(() => vi.useFakeTimers({ now: 1_000_000 }));
  afterEach(() => {
    vi.useRealTimers();
    localStorage.clear();
  });

  function setup() {
    const ble = new FakeConnector();
    const engine = fakeEngine();
    const repo = { subscribe: () => () => {} } as unknown as TaskRepository;
    const m = new ConnectionManager(repo, engine as unknown as SyncEngine, { ble, simulator: new FakeConnector() as unknown as Connector }, 'ws://x');
    const label = () => syncLabel(engine.status, m.state, Date.now()).text;
    return { ble, engine, m, label };
  }

  it('shows the six states: connecting, connected/synced, lost, retrying, back again', async () => {
    const { ble, engine, m, label } = setup();
    expect(label()).toBe('Kein Roboter'); // nothing chosen yet
    const p = m.connect('ble');
    expect(label()).toBe(CONNECTION_TEXT.connecting);
    await p;
    expect(engine.syncs).toBe(1); // sync right after connecting
    expect(label()).toBe('Synchronisiert');
    engine.status.phase = 'syncing';
    expect(label()).toBe(CONNECTION_TEXT.syncing);
    engine.status.phase = 'connected';
    expect(label()).toBe(CONNECTION_TEXT.connected);
    engine.status.phase = 'synced';

    // Out of range: "Verbindung verloren", then "Erneuter Verbindungsversuch".
    ble.inRange = false;
    ble.sessions[0].drop();
    expect(label()).toBe(CONNECTION_TEXT.lost);
    await vi.advanceTimersByTimeAsync(LOST_SHOW_MS + 100);
    expect(label()).toBe(CONNECTION_TEXT.retrying);

    // Back in range: reconnects by itself and syncs again.
    ble.inRange = true;
    await vi.advanceTimersByTimeAsync(BACKOFF_MS[BACKOFF_MS.length - 1] + 100);
    expect(engine.attached).toBe(true);
    expect(engine.syncs).toBe(2);
    expect(m.state.lostAt).toBeNull();
    expect(label()).toBe('Synchronisiert');
  });

  it('reconnects with growing delays, never faster than the backoff', async () => {
    const { ble, m } = setup();
    await m.connect('ble');
    ble.inRange = false;
    const lostAt = Date.now();
    ble.sessions[0].drop();
    await vi.advanceTimersByTimeAsync(5 * 60_000);
    const t = ble.reconnects.map((x) => x - lostAt);
    expect(t.length).toBeGreaterThan(5);
    // Gaps follow the backoff table, then stay at its maximum (30 s).
    const gaps = t.map((x, i) => (i === 0 ? x : x - t[i - 1]));
    for (let i = 0; i < gaps.length; i++) expect(gaps[i]).toBeGreaterThanOrEqual(BACKOFF_MS[Math.min(i, BACKOFF_MS.length - 1)]);
    expect(ble.reconnects.length).toBeLessThan(15); // 5 minutes: no rapid loop
  });

  it('never opens a second connection while one is being made or exists', async () => {
    const { ble, m } = setup();
    const a = m.connect('ble');
    const b = m.connect('ble'); // double tap on "Verbinden"
    await Promise.all([a, b]);
    expect(ble.picks).toBe(1);
    // The robot is connected: the reconnect path does nothing.
    await m.resume();
    expect(ble.reconnects.length).toBe(0);
  });

  it('a deliberate disconnect is not "lost" and does not reconnect', async () => {
    const { ble, m, label } = setup();
    await m.connect('ble');
    await m.disconnect();
    ble.sessions[0].drop();
    await vi.advanceTimersByTimeAsync(60_000);
    expect(ble.reconnects.length).toBe(0);
    expect(label()).toBe(CONNECTION_TEXT.notConnected);
  });
});
