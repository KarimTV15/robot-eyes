// Development transport: talks to the desktop emulator's virtual BLE robot
// (src/hardware/desktop/WsBridge.cpp) over a local WebSocket. Every message is
// one GATT operation, so the full protocol and sync code runs unchanged.
// This is NOT Bluetooth - the UI labels it "Simulator" everywhere.
import { TransportError, type Availability, type Connector, type RobotSession } from './types';

export const DEFAULT_SIMULATOR_URL = 'ws://127.0.0.1:8765';

const OP = {
  connect: 0x01,
  disconnect: 0x02,
  read: 0x03,
  write: 0x04,
  subscribe: 0x05,
  fault: 0x06,
  device: 0x80,
  connected: 0x81,
  notify: 0x82,
  value: 0x83,
  writeResult: 0x84,
  subscribed: 0x85,
  disconnected: 0x86,
  faultResult: 0x87,
} as const;
const CHR = { info: 0, status: 1, command: 2, data: 3, ack: 4 } as const;

export interface SimulatorDevice {
  name: string;
  simulator: true;
  service: string;
  storeId: string;
  security: 'passkey' | 'open';
}

type Pending = { resolve: (v: Uint8Array) => void; reject: (e: Error) => void; timer: ReturnType<typeof setTimeout> };

const OP_TIMEOUT_MS = 4000;

export class SimulatorSession implements RobotSession {
  readonly kind = 'simulator' as const;
  readonly deviceId: string;
  readonly maxWrite: number;
  private reqId = 0;
  private writes = new Map<number, Pending>();
  private reads = new Map<number, Pending[]>();
  private subWaiters: Pending[] = [];
  private onAck: ((f: Uint8Array) => void) | null = null;
  private onStatus: ((v: Uint8Array) => void) | null = null;
  private disconnectCbs: (() => void)[] = [];
  private open = true;
  faultResults: ((json: unknown) => void)[] = [];

  constructor(
    private ws: WebSocket,
    readonly device: SimulatorDevice,
    readonly attMtu: number,
  ) {
    this.deviceId = `sim:${device.storeId}`;
    this.maxWrite = attMtu - 3;
    ws.addEventListener('message', (e) => this.onMessage(new Uint8Array(e.data as ArrayBuffer)));
    ws.addEventListener('close', () => this.lost());
    ws.addEventListener('error', () => this.lost());
  }

  get name(): string {
    return this.device.name;
  }
  get connected(): boolean {
    return this.open;
  }

  private lost(): void {
    if (!this.open) return;
    this.open = false;
    const err = new TransportError('Verbindung zur Simulation geschlossen', 'disconnected');
    for (const p of this.writes.values()) {
      clearTimeout(p.timer);
      p.reject(err);
    }
    this.writes.clear();
    for (const list of this.reads.values())
      for (const p of list) {
        clearTimeout(p.timer);
        p.reject(err);
      }
    this.reads.clear();
    for (const p of this.subWaiters) {
      clearTimeout(p.timer);
      p.reject(err);
    }
    this.subWaiters = [];
    try {
      this.ws.close();
    } catch {
      /* ignore */
    }
    for (const cb of this.disconnectCbs) cb();
  }

  private onMessage(m: Uint8Array): void {
    if (m.length === 0) return;
    switch (m[0]) {
      case OP.notify:
        if (m[1] === CHR.ack) this.onAck?.(m.slice(2));
        else if (m[1] === CHR.status) this.onStatus?.(m.slice(2));
        break;
      case OP.value: {
        const list = this.reads.get(m[1]);
        const p = list?.shift();
        if (p) {
          clearTimeout(p.timer);
          p.resolve(m.slice(2));
        }
        break;
      }
      case OP.writeResult: {
        const id = m[1] | (m[2] << 8);
        const p = this.writes.get(id);
        if (p) {
          this.writes.delete(id);
          clearTimeout(p.timer);
          if (m[3] === 1) p.resolve(new Uint8Array(0));
          else p.reject(new TransportError('write rejected', 'gatt'));
        }
        break;
      }
      case OP.subscribed: {
        const p = this.subWaiters.shift();
        if (p) {
          clearTimeout(p.timer);
          p.resolve(new Uint8Array(0));
        }
        break;
      }
      case OP.disconnected:
        this.lost();
        break;
      case OP.faultResult: {
        const json = JSON.parse(new TextDecoder().decode(m.slice(1)));
        const cb = this.faultResults.shift();
        cb?.(json);
        break;
      }
    }
  }

  private send(bytes: Uint8Array): void {
    if (!this.open) throw new TransportError('not connected', 'disconnected');
    this.ws.send(new Uint8Array(bytes));
  }

  private pending(reject: (e: Error) => void, what: string): ReturnType<typeof setTimeout> {
    return setTimeout(() => {
      reject(new TransportError(`${what} timed out`, 'timeout'));
    }, OP_TIMEOUT_MS);
  }

  private read(chr: number): Promise<Uint8Array> {
    return new Promise((resolve, reject) => {
      const list = this.reads.get(chr) ?? [];
      const entry: Pending = { resolve, reject, timer: this.pending(reject, 'read') };
      list.push(entry);
      this.reads.set(chr, list);
      try {
        this.send(new Uint8Array([OP.read, chr]));
      } catch (e) {
        clearTimeout(entry.timer);
        reject(e as Error);
      }
    });
  }

  readInfo(): Promise<Uint8Array> {
    return this.read(CHR.info);
  }
  readStatus(): Promise<Uint8Array> {
    return this.read(CHR.status);
  }

  write(channel: 'command' | 'data', frame: Uint8Array): Promise<void> {
    return new Promise((resolve, reject) => {
      const id = (this.reqId = (this.reqId + 1) & 0xffff);
      const msg = new Uint8Array(4 + frame.length);
      msg[0] = OP.write;
      msg[1] = channel === 'command' ? CHR.command : CHR.data;
      msg[2] = id & 0xff;
      msg[3] = id >> 8;
      msg.set(frame, 4);
      this.writes.set(id, { resolve: () => resolve(), reject, timer: this.pending(reject, 'write') });
      try {
        this.send(msg);
      } catch (e) {
        clearTimeout(this.writes.get(id)!.timer);
        this.writes.delete(id);
        reject(e as Error);
      }
    });
  }

  async subscribe(onAck: (frame: Uint8Array) => void, onStatus: (value: Uint8Array) => void): Promise<void> {
    this.onAck = onAck;
    this.onStatus = onStatus;
    for (const chr of [CHR.ack, CHR.status]) {
      await new Promise<Uint8Array>((resolve, reject) => {
        this.subWaiters.push({ resolve, reject, timer: this.pending(reject, 'subscribe') });
        this.send(new Uint8Array([OP.subscribe, chr, 1]));
      });
    }
  }

  onDisconnect(cb: () => void): void {
    this.disconnectCbs.push(cb);
  }

  async disconnect(): Promise<void> {
    if (!this.open) return;
    try {
      this.send(new Uint8Array([OP.disconnect]));
    } catch {
      /* ignore */
    }
    this.lost();
  }

  /** Test/demo faults applied by the virtual robot (see WsBridge::handleFault). */
  fault(f: { drop?: number; corrupt?: boolean; duplicate?: boolean; cutAfter?: number; disconnect?: boolean; restart?: boolean }): Promise<unknown> {
    return new Promise((resolve) => {
      this.faultResults.push(resolve);
      const json = new TextEncoder().encode(JSON.stringify(f));
      const msg = new Uint8Array(1 + json.length);
      msg[0] = OP.fault;
      msg.set(json, 1);
      this.send(msg);
    });
  }
}

const CONNECT_ATTEMPTS = 4;
const CONNECT_RETRY_MS = 150;

export class SimulatorConnector implements Connector {
  readonly kind = 'simulator' as const;
  readonly label = 'Desktop-Simulation';

  constructor(
    public url: string = DEFAULT_SIMULATOR_URL,
    private attMtu = 185, // what iOS typically negotiates
  ) {}

  async availability(): Promise<Availability> {
    if (typeof WebSocket === 'undefined') return { ok: false, reason: 'no-api', detail: 'WebSocket ist nicht verfügbar.' };
    return { ok: true };
  }

  pickAndConnect(): Promise<RobotSession> {
    return this.connect();
  }

  async reconnect(): Promise<RobotSession | null> {
    try {
      return await this.connect();
    } catch {
      return null;
    }
  }

  /**
   * Like a real robot, the virtual one serves one phone at a time. Right after
   * a disconnect it needs a moment (one emulator frame) to notice the close,
   * so a refused connection is retried briefly, like waiting for advertising.
   */
  async connect(): Promise<SimulatorSession> {
    let last: unknown;
    for (let attempt = 0; attempt < CONNECT_ATTEMPTS; attempt++) {
      if (attempt > 0) await new Promise((r) => setTimeout(r, CONNECT_RETRY_MS));
      try {
        return await this.connectOnce();
      } catch (e) {
        last = e;
        if (!(e instanceof TransportError) || e.code !== 'not-found') throw e;
      }
    }
    throw last;
  }

  private connectOnce(): Promise<SimulatorSession> {
    return new Promise((resolve, reject) => {
      let ws: WebSocket;
      try {
        ws = new WebSocket(this.url);
      } catch (e) {
        reject(new TransportError(`${this.url} kann nicht geöffnet werden: ${(e as Error).message}`, 'not-found'));
        return;
      }
      ws.binaryType = 'arraybuffer';
      let device: SimulatorDevice | null = null;
      const timer = setTimeout(() => {
        ws.close();
        reject(new TransportError('Die Simulation antwortet nicht. Läuft der Emulator?', 'timeout'));
      }, OP_TIMEOUT_MS);
      const fail = () => {
        clearTimeout(timer);
        reject(new TransportError(`Keine Simulation unter ${this.url}. Starte zuerst RobotEyesEmulator.exe.`, 'not-found'));
      };
      ws.addEventListener('error', fail, { once: true });
      const onMsg = (e: MessageEvent) => {
        const m = new Uint8Array(e.data as ArrayBuffer);
        if (m[0] === OP.device) {
          device = JSON.parse(new TextDecoder().decode(m.slice(1))) as SimulatorDevice;
          const c = new Uint8Array([OP.connect, this.attMtu & 0xff, this.attMtu >> 8]);
          ws.send(c);
        } else if (m[0] === OP.connected && device) {
          clearTimeout(timer);
          ws.removeEventListener('message', onMsg);
          ws.removeEventListener('error', fail);
          const mtu = m[1] | (m[2] << 8);
          resolve(new SimulatorSession(ws, device, mtu));
        }
      };
      ws.addEventListener('message', onMsg);
    });
  }
}
