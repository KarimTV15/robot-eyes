// Connection lifecycle around the SyncEngine: choosing a robot, remembering
// it, reconnecting after link loss, syncing when the app returns to the
// foreground and after local changes. iOS suspends background pages, so
// nothing here promises background sync - it catches up when visible again.
import type { TaskRepository } from '../db/repository';
import type { Availability, Connector, ConnectorKind, RobotSession } from '../ble/types';
import { TransportError } from '../ble/types';
import type { SyncEngine } from './engine';

export interface RememberedDevice {
  kind: ConnectorKind;
  id: string;
  name: string;
}

export interface ConnectionState {
  availability: Partial<Record<ConnectorKind, Availability>>;
  device: RememberedDevice | null;
  autoReconnect: boolean;
  reconnecting: boolean;
  /** A reconnect needs a tap (browser cannot reconnect without the chooser). */
  needsGesture: boolean;
  /** When the link dropped unexpectedly ("Verbindung verloren"), else null. */
  lostAt: number | null;
  simulatorUrl: string;
}

const STORAGE_KEY = 'robot-tasks.connection.v1';
/** Reconnect delays: quick at first, then every 30 s while the app is open. */
export const BACKOFF_MS = [1000, 2000, 5000, 10_000, 30_000];
/** How long "Verbindung verloren" stays before "Erneuter Verbindungsversuch". */
export const LOST_SHOW_MS = 4000;

interface Persisted {
  device: RememberedDevice | null;
  autoReconnect: boolean;
  simulatorUrl?: string;
}

function load(): Persisted {
  try {
    const p = JSON.parse(localStorage.getItem(STORAGE_KEY) ?? 'null') as Persisted | null;
    if (p && typeof p.autoReconnect === 'boolean') return p;
  } catch {
    /* ignore */
  }
  return { device: null, autoReconnect: true };
}

export class ConnectionManager {
  private st: ConnectionState;
  private listeners = new Set<(s: ConnectionState) => void>();
  private attempt = 0;
  private timer: ReturnType<typeof setTimeout> | null = null;
  private busy = false;
  private lostTimer: ReturnType<typeof setTimeout> | null = null;
  /** Reconnect attempts since the last loss (for tests and the device screen). */
  reconnectAttempts = 0;

  constructor(
    private repo: TaskRepository,
    private engine: SyncEngine,
    private connectors: Record<ConnectorKind, Connector & { url?: string }>,
    defaultSimulatorUrl: string,
  ) {
    const p = typeof localStorage !== 'undefined' ? load() : { device: null, autoReconnect: true };
    this.st = {
      availability: {},
      device: p.device,
      autoReconnect: p.autoReconnect,
      reconnecting: false,
      needsGesture: false,
      lostAt: null,
      simulatorUrl: p.simulatorUrl ?? defaultSimulatorUrl,
    };
    if (this.connectors.simulator.url !== undefined) this.connectors.simulator.url = this.st.simulatorUrl;
    // Every local change -> (debounced) sync.
    this.repo.subscribe((kind) => kind === 'tasks' && this.engine.requestSync('local-change'));
    if (typeof document !== 'undefined') {
      document.addEventListener('visibilitychange', () => {
        if (document.visibilityState === 'visible') this.onForeground();
      });
      window.addEventListener('online', () => this.onForeground());
    }
  }

  get state(): ConnectionState {
    return this.st;
  }
  subscribe(fn: (s: ConnectionState) => void): () => void {
    this.listeners.add(fn);
    fn(this.st);
    return () => this.listeners.delete(fn);
  }
  private set(patch: Partial<ConnectionState>): void {
    this.st = { ...this.st, ...patch };
    try {
      localStorage.setItem(
        STORAGE_KEY,
        JSON.stringify({ device: this.st.device, autoReconnect: this.st.autoReconnect, simulatorUrl: this.st.simulatorUrl } satisfies Persisted),
      );
    } catch {
      /* private mode: fine */
    }
    for (const fn of this.listeners) fn(this.st);
  }

  async refreshAvailability(): Promise<void> {
    const availability: ConnectionState['availability'] = {};
    for (const [kind, c] of Object.entries(this.connectors) as [ConnectorKind, Connector][]) availability[kind] = await c.availability();
    this.set({ availability });
  }

  setSimulatorUrl(url: string): void {
    if (this.connectors.simulator.url !== undefined) this.connectors.simulator.url = url;
    this.set({ simulatorUrl: url });
  }

  /** User tapped "Connect" (a user gesture: the browser may show its chooser). */
  async connect(kind: ConnectorKind): Promise<void> {
    if (this.busy) return;
    this.busy = true;
    this.cancelReconnect();
    this.engine.setConnecting();
    try {
      const session = await this.connectors[kind].pickAndConnect();
      await this.adopt(kind, session);
      this.set({ autoReconnect: true, needsGesture: false });
    } catch (e) {
      const err = e as Error;
      this.engine.setError(err instanceof TransportError && err.code === 'cancelled' ? 'Kein Roboter ausgewählt.' : err.message);
      throw err;
    } finally {
      this.busy = false;
    }
  }

  /** User tapped "Disconnect": stay disconnected until the next connect. */
  async disconnect(): Promise<void> {
    this.cancelReconnect();
    this.set({ autoReconnect: false, lostAt: null });
    this.engine.detach(false);
  }

  async forget(): Promise<void> {
    await this.disconnect();
    this.set({ device: null });
  }

  /** Called at startup and when the page becomes visible. */
  async resume(): Promise<void> {
    await this.refreshAvailability();
    if (!this.engine.attached && this.st.device && this.st.autoReconnect) this.tryReconnect();
  }

  private onForeground(): void {
    if (this.engine.attached) this.engine.requestSync('foreground', 0);
    else if (this.st.device && this.st.autoReconnect) {
      this.attempt = 0;
      this.tryReconnect();
    }
  }

  private async adopt(kind: ConnectorKind, session: RobotSession): Promise<void> {
    session.onDisconnect(() => {
      // Link lost (out of range, robot restarted, app suspended ...).
      if (!this.st.autoReconnect) return; // the user disconnected
      this.set({ lostAt: Date.now() });
      // Re-render once "Verbindung verloren" has been shown long enough.
      if (this.lostTimer) clearTimeout(this.lostTimer);
      this.lostTimer = setTimeout(() => {
        this.lostTimer = null;
        this.set({});
      }, LOST_SHOW_MS + 50);
      this.scheduleReconnect();
    });
    await this.engine.attach(session);
    this.attempt = 0;
    this.reconnectAttempts = 0;
    this.set({ device: { kind, id: session.deviceId, name: session.name }, reconnecting: false, needsGesture: false, lostAt: null });
  }

  private cancelReconnect(): void {
    if (this.timer) clearTimeout(this.timer);
    this.timer = null;
    if (this.st.reconnecting) this.set({ reconnecting: false });
  }

  private scheduleReconnect(): void {
    if (this.timer || !this.st.device) return;
    const delay = BACKOFF_MS[Math.min(this.attempt, BACKOFF_MS.length - 1)];
    this.attempt++;
    this.set({ reconnecting: true });
    this.timer = setTimeout(() => {
      this.timer = null;
      this.tryReconnect();
    }, delay);
  }

  private async tryReconnect(): Promise<void> {
    const d = this.st.device;
    if (!d || this.busy || this.engine.attached) return;
    if (typeof document !== 'undefined' && document.visibilityState === 'hidden') {
      this.set({ reconnecting: false }); // resumes on visibilitychange
      return;
    }
    this.busy = true;
    this.reconnectAttempts++;
    this.set({ reconnecting: true });
    this.engine.setConnecting();
    try {
      const session = await this.connectors[d.kind].reconnect(d.id);
      if (!session) {
        // Browser cannot reconnect silently: ask for one tap.
        this.engine.setError(
          d.kind === 'simulator'
            ? 'Tippe auf „Mit Simulation verbinden“, um die Verbindung wiederherzustellen.'
            : 'Tippe auf „Roboter erneut verbinden“, um die Verbindung wiederherzustellen.',
        );
        this.set({ reconnecting: false, needsGesture: true });
        return;
      }
      await this.adopt(d.kind, session);
    } catch (e) {
      this.engine.setError((e as Error).message);
      this.busy = false;
      this.scheduleReconnect();
      return;
    } finally {
      this.busy = false;
    }
  }
}
