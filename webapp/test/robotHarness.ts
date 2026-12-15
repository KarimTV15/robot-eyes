// Starts the real robot code (the desktop emulator, hidden window) with its
// virtual BLE bridge, for interop tests of the web app's protocol/sync code.
import { spawn, type ChildProcessWithoutNullStreams } from 'node:child_process';
import { existsSync, mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { IDBFactory } from 'fake-indexeddb';
import { TaskRepository } from '../src/db/repository';
import { SimulatorConnector, type SimulatorSession } from '../src/ble/simulator';
import { SyncEngine, type SyncStatus } from '../src/sync/engine';

export const EMULATOR = resolve(__dirname, '../../build/release/', process.platform === 'win32' ? 'RobotEyesEmulator.exe' : 'RobotEyesEmulator');
export const haveEmulator = existsSync(EMULATOR);

export interface RobotDump {
  ok: boolean;
  taskCount: number;
  revision: number;
  syncId: string;
  pending: number;
  indicator: string;
  presence?: string;
  coverView?: string;
  coverKey?: string;
  coversReceived?: number;
  coverPixel0?: number;
  tasks: { id: string; title: string; completed: boolean; priority: number }[];
}

let nextPort = 21000 + Math.floor(Math.random() * 20000);

export class Robot {
  proc!: ChildProcessWithoutNullStreams;
  port = 0;
  log = '';
  constructor(readonly dataDir: string) {}

  static async start(dataDir = mkdtempSync(join(tmpdir(), 'robot-data-'))): Promise<Robot> {
    const r = new Robot(dataDir);
    await r.launch();
    return r;
  }

  async launch(): Promise<void> {
    this.port = nextPort++;
    this.log = '';
    this.proc = spawn(EMULATOR, ['--hidden', '--no-boot', '--no-phone', '--ws-port', String(this.port), '--data', this.dataDir, '--seed', '42'], {
      stdio: 'pipe',
    });
    this.proc.stdout.setEncoding('utf8');
    this.proc.stderr.setEncoding('utf8');
    this.proc.stdout.on('data', (d: string) => (this.log += d));
    this.proc.stderr.on('data', (d: string) => (this.log += d));
    await this.waitForLog('Virtual BLE robot for the web app', 10_000);
  }

  async waitForLog(text: string, ms: number): Promise<void> {
    const t0 = Date.now();
    while (!this.log.includes(text)) {
      if (Date.now() - t0 > ms) throw new Error(`robot did not print "${text}". Log:\n${this.log}`);
      if (this.proc.exitCode !== null) throw new Error(`robot exited (${this.proc.exitCode}). Log:\n${this.log}`);
      await sleep(25);
    }
  }

  get url(): string {
    return `ws://127.0.0.1:${this.port}`;
  }

  /** Kills the process: like pulling the power plug. Storage survives. */
  async kill(): Promise<void> {
    if (this.proc.exitCode !== null) return;
    const done = new Promise((r) => this.proc.once('exit', r));
    this.proc.kill();
    await done;
  }

  async stop(removeData = true): Promise<void> {
    await this.kill();
    if (removeData) rmSync(this.dataDir, { recursive: true, force: true });
  }
}

export function sleep(ms: number): Promise<void> {
  return new Promise((r) => setTimeout(r, ms));
}

/** A phone: its own IndexedDB, sync engine and simulator connection. */
export class Phone {
  session: SimulatorSession | null = null;
  statuses: SyncStatus[] = [];
  private constructor(
    readonly repo: TaskRepository,
    readonly engine: SyncEngine,
    readonly factory: IDBFactory,
  ) {
    engine.subscribe((s) => this.statuses.push(s));
  }

  static async create(factory = new IDBFactory(), name = 'phone'): Promise<Phone> {
    const repo = await TaskRepository.open({ factory, name });
    // Short timeouts keep failure-path tests fast; the protocol is unchanged.
    const engine = new SyncEngine(repo, { replyTimeoutMs: 1500, debounceMs: 30, errorRetryMs: 300 });
    repo.subscribe((kind) => kind === 'tasks' && engine.requestSync('local-change'));
    return new Phone(repo, engine, factory);
  }

  async connect(robot: Robot, mtu = 185): Promise<SimulatorSession> {
    const s = await new SimulatorConnector(robot.url, mtu).connect();
    this.session = s;
    await this.engine.attach(s);
    return s;
  }

  /** Waits until the engine reports a sync confirmed after `since`. */
  async synced(since = 0, ms = 15_000): Promise<void> {
    const t0 = Date.now();
    for (;;) {
      const s = this.engine.status;
      if (s.phase === 'synced' && (s.lastSyncAt ?? 0) >= since && !this.engine['running'] && !this.engine['debounceTimer']) return;
      if (Date.now() - t0 > ms) throw new Error(`no sync within ${ms} ms: ${JSON.stringify({ phase: s.phase, err: s.lastError })}`);
      await sleep(20);
    }
  }

  async dump(): Promise<RobotDump> {
    return (await this.session!.fault({})) as RobotDump;
  }

  close(): void {
    this.engine.detach(false);
    this.repo.close();
  }
}
