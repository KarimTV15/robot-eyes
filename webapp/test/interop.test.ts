// @vitest-environment node
//
// Interop tests: the web app's protocol + sync code (TypeScript) against the
// real robot code (C++ RobotLink in the desktop emulator) over the virtual BLE
// bridge. Nothing is mocked on the robot side; faults are injected in transit.
import { afterEach, beforeAll, describe, expect, it } from 'vitest';
import { Phone, Robot, haveEmulator, sleep } from './robotHarness';
import { LIMITS } from '../src/protocol/generated';
import { CoverController } from '../src/media/coverSync';

async function waitFor(cond: () => Promise<boolean>, ms: number): Promise<void> {
  const t0 = Date.now();
  while (!(await cond())) {
    if (Date.now() - t0 > ms) throw new Error(`condition not met within ${ms} ms`);
    await sleep(50);
  }
}

const suite = haveEmulator ? describe : describe.skip;
if (!haveEmulator) console.warn('interop tests skipped: build the emulator first (build.ps1)');

let robots: Robot[] = [];
let phones: Phone[] = [];

async function robot(dataDir?: string) {
  const r = await Robot.start(dataDir);
  robots.push(r);
  return r;
}
async function phone(name?: string, factory?: Phone['factory']) {
  const p = await Phone.create(factory, name);
  phones.push(p);
  return p;
}

afterEach(async () => {
  for (const p of phones) p.close();
  for (const r of robots) await r.stop();
  phones = [];
  robots = [];
});

suite('web app <-> robot (virtual BLE)', () => {
  beforeAll(() => {
    expect(haveEmulator).toBe(true);
  });

  it('initial sync: identity check, snapshot, robot confirms with an ack', async () => {
    const r = await robot();
    const p = await phone();
    await p.repo.create({ title: 'Test the robot', priority: 'high' });
    await p.repo.create({ title: 'Second task', description: 'details stay on the phone' });
    await p.connect(r);
    await p.synced();
    const d = await p.dump();
    expect(d.taskCount).toBe(2);
    expect(d.tasks.map((t) => t.title).sort()).toEqual(['Second task', 'Test the robot']);
    expect(d.tasks.find((t) => t.title === 'Test the robot')!.priority).toBe(2); // High
    expect(d.indicator).toBe('synced');
    const meta = await p.repo.syncMeta();
    expect(d.syncId).toBe(meta.syncId);
    expect(d.revision).toBe(meta.revision);
    const rec = (await p.repo.robots())[0];
    expect(rec.ackedRevision).toBe(meta.revision);
    expect(p.engine.status.robot?.storeId).toMatch(/^[0-9a-f]{16}$/);
    // "synced" was only reported after the robot's ack: never before "syncing".
    const phases = p.statuses.map((s) => s.phase);
    expect(phases.indexOf('syncing')).toBeLessThan(phases.indexOf('synced'));
  });

  it('incremental sync: create, edit, complete, reopen, delete arrive as deltas', async () => {
    const r = await robot();
    const p = await phone();
    const a = await p.repo.create({ title: 'A' });
    const b = await p.repo.create({ title: 'B' });
    await p.connect(r);
    await p.synced();
    const t0 = Date.now();
    await p.repo.create({ title: 'C' });
    await p.repo.update(a.id, { title: 'A edited', priority: 'low' });
    await p.repo.setCompleted(b.id, true);
    await p.synced(t0);
    let d = await p.dump();
    expect(d.tasks.map((t) => [t.title, t.completed]).sort()).toEqual([
      ['A edited', false],
      ['B', true],
      ['C', false],
    ]);
    const t1 = Date.now();
    await p.repo.setCompleted(b.id, false);
    await p.repo.remove(a.id);
    await p.synced(t1);
    d = await p.dump();
    expect(d.tasks.map((t) => [t.title, t.completed]).sort()).toEqual([
      ['B', false],
      ['C', false],
    ]);
    expect(d.revision).toBe((await p.repo.syncMeta()).revision);
  });

  it('a tap on the robot reaches the phone (changesAvailable -> getChanges -> changesAck)', async () => {
    const r = await robot();
    const p = await phone();
    const a = await p.repo.create({ title: 'Water the plants' });
    await p.connect(r);
    await p.synced();
    const t0 = Date.now();
    await p.session!.fault({ toggle: a.id } as never);
    await sleep(50);
    await p.synced(t0);
    expect((await p.repo.get(a.id))!.completed).toBe(true);
    const d = await p.dump();
    expect(d.pending).toBe(0);
    expect(d.tasks[0].completed).toBe(true);
  });

  it('conflict: an iPhone edit wins over an older robot toggle, nothing silently lost', async () => {
    const r = await robot();
    const p = await phone();
    const a = await p.repo.create({ title: 'Call the dentist' });
    await p.connect(r);
    await p.synced();
    // Phone goes away; the robot is tapped meanwhile; the phone edits the same task.
    p.engine.detach(false);
    // A raw connection (no sync engine) performs the tap on the robot.
    const { SimulatorConnector } = await import('../src/ble/simulator');
    const raw = await new SimulatorConnector(r.url).connect();
    await raw.fault({ toggle: a.id } as never);
    const mid = (await raw.fault({})) as { pending: number };
    expect(mid.pending).toBe(1);
    await raw.disconnect();
    await p.repo.update(a.id, { title: 'Call the dentist (moved to Friday)' });
    const t0 = Date.now();
    await p.connect(r);
    await p.synced(t0);
    const t = (await p.repo.get(a.id))!;
    expect(t.completed).toBe(false); // phone edit is newer -> robot toggle rejected
    expect(p.engine.status.notice).toMatch(/diese Version bleibt/);
    const d = await p.dump();
    expect(d.pending).toBe(0);
    expect(d.tasks[0]).toMatchObject({ title: 'Call the dentist (moved to Friday)', completed: false });
  });

  it('interrupted transfer keeps the last valid snapshot; the next connection completes it', async () => {
    const r = await robot();
    const p = await phone();
    for (const t of ['one', 'two', 'three']) await p.repo.create({ title: t });
    await p.connect(r);
    await p.synced();
    const before = await p.dump();
    // Cut the link after 3 more frames, then make a large change.
    await p.session!.fault({ cutAfter: 3 });
    for (let i = 0; i < 30; i++) await p.repo.create({ title: `Bulk task ${i} with a reasonably long title to need many frames` });
    await sleep(800);
    expect(p.engine.status.phase).toBe('disconnected');
    // Inspect the robot without syncing.
    const { SimulatorConnector } = await import('../src/ble/simulator');
    const raw = await new SimulatorConnector(r.url).connect();
    const mid = (await raw.fault({})) as typeof before;
    expect(mid.taskCount).toBe(3);
    expect(mid.revision).toBe(before.revision);
    expect(mid.tasks.map((t) => t.title).sort()).toEqual(['one', 'three', 'two']);
    await raw.disconnect();
    // Reconnect -> full list arrives.
    const t0 = Date.now();
    await p.connect(r);
    await p.synced(t0);
    expect((await p.dump()).taskCount).toBe(33);
  });

  it('recovers from corrupted, missing and duplicated frames', async () => {
    const r = await robot();
    const p = await phone();
    await p.repo.create({ title: 'seed' });
    await p.connect(r, 23); // smallest MTU: many frames
    await p.synced();
    for (const fault of [{ corrupt: true }, { drop: 1 }, { duplicate: true }, { drop: 3 }]) {
      await p.session!.fault(fault);
      const t0 = Date.now();
      const t = await p.repo.create({ title: `after ${JSON.stringify(fault)} – Grüße 😀` });
      await p.synced(t0);
      const d = await p.dump();
      expect(d.tasks.some((x) => x.id === t.id && x.title === t.title)).toBe(true);
      expect(d.revision).toBe((await p.repo.syncMeta()).revision);
    }
  });

  it('times out, retries, reports an error and recovers by itself', async () => {
    const r = await robot();
    const p = await phone();
    await p.repo.create({ title: 'x' });
    await p.connect(r);
    await p.synced();
    // Swallow many frames: every attempt of the next message fails.
    await p.session!.fault({ drop: 1000 });
    await p.repo.create({ title: 'y' });
    const t0 = Date.now();
    while (p.engine.status.phase !== 'error') {
      if (Date.now() - t0 > 15_000) throw new Error('no error reported');
      await sleep(50);
    }
    expect(p.engine.status.lastError).toMatch(/antwortet nicht/);
    expect((await p.repo.all()).length).toBe(2); // local data untouched
    await p.session!.fault({ drop: 0 });
    await p.synced(t0, 20_000);
    expect((await p.dump()).taskCount).toBe(2);
  });

  it('large list with long, Unicode and emoji titles at ATT MTU 23 and 247', async () => {
    for (const mtu of [23, 247]) {
      const r = await robot();
      const p = await phone(`big-${mtu}`);
      const titles: string[] = [];
      for (let i = 0; i < 130; i++) {
        const title = i % 3 === 0 ? `Äpfel, Öl & Süßes kaufen #${i} – ${'sehr lang '.repeat(20)}` : i % 3 === 1 ? `Emoji ${i} 🤖👀✅ “quotes” \\ "x"` : `Task ${i}`;
        titles.push(title);
        const t = await p.repo.create({ title, priority: i % 7 === 0 ? 'high' : 'normal' });
        if (i % 10 === 0) await p.repo.setCompleted(t.id, true);
      }
      await p.connect(r, mtu);
      await p.synced(0, 60_000);
      const d = await p.dump();
      expect(d.taskCount).toBe(LIMITS.maxTasks);
      expect(p.engine.status.limitedTo).toBe(LIMITS.maxTasks);
      expect(d.tasks.filter((t) => !t.completed).length).toBe(LIMITS.maxTasks); // active first
      for (const t of d.tasks) {
        expect(new TextEncoder().encode(t.title).length).toBeLessThanOrEqual(LIMITS.maxTitleBytes);
        expect(t.title).not.toContain('�');
      }
      expect(d.tasks.some((t) => t.title.startsWith('Äpfel, Öl & Süßes kaufen'))).toBe(true);
      expect(d.tasks.some((t) => t.title.includes('🤖👀✅ “quotes” \\ "x"'))).toBe(true);
      p.close();
      phones = phones.filter((x) => x !== p);
      await r.stop();
      robots = robots.filter((x) => x !== r);
    }
  });

  it('robot restart (power loss): list restored from storage, then a confirm-only delta', async () => {
    const r = await robot();
    const p = await phone();
    await p.repo.create({ title: 'Survives a reboot' });
    await p.connect(r);
    await p.synced();
    const before = await p.dump();
    p.engine.detach(false);
    await r.kill(); // no shutdown handler: like pulling the plug
    await r.launch(); // same data folder
    const t0 = Date.now();
    await p.connect(r);
    await p.synced(t0);
    const d = await p.dump();
    expect(d.tasks.map((t) => t.title)).toEqual(['Survives a reboot']);
    expect(d.syncId).toBe(before.syncId);
    expect(d.revision).toBe(before.revision);
  });

  it('app restart keeps tasks and the robot record; a reinstall sends a full snapshot', async () => {
    const r = await robot();
    const p1 = await phone('restart');
    await p1.repo.create({ title: 'kept' });
    await p1.connect(r);
    await p1.synced();
    const factory = p1.factory;
    p1.close();
    phones = phones.filter((x) => x !== p1);
    const p2 = await phone('restart', factory);
    expect((await p2.repo.all()).map((t) => t.title)).toEqual(['kept']);
    expect((await p2.repo.robots()).length).toBe(1);
    await p2.connect(r);
    await p2.synced();
    expect((await p2.dump()).tasks.map((t) => t.title)).toEqual(['kept']);
    p2.close();
    phones = phones.filter((x) => x !== p2);
    // Reinstall: new database, new syncId -> snapshot replaces the robot's list.
    const p3 = await phone('reinstalled');
    await p3.repo.create({ title: 'new install' });
    await p3.connect(r);
    await p3.synced();
    const d = await p3.dump();
    expect(d.tasks.map((t) => t.title)).toEqual(['new install']);
    expect(d.syncId).toBe((await p3.repo.syncMeta()).syncId);
  });

  it('empty list, invalid payloads and garbage frames never break the robot', async () => {
    const r = await robot();
    const p = await phone();
    await p.connect(r);
    await p.synced();
    expect((await p.dump()).taskCount).toBe(0);
    // Garbage straight into the robot's characteristics.
    const s = p.session!;
    await s.write('data', new Uint8Array([0xb1, 0x77, 0, 0, 5, 0, 0, 0, 1, 2, 3, 4, 0x7b]));
    await s.write('command', new Uint8Array([1, 2, 3]));
    await s.write('data', new Uint8Array(20).fill(0xff));
    // Valid framing, invalid JSON / unknown type.
    const { FrameEncoder } = await import('../src/protocol/frames');
    for (const body of ['{not json', '{"type":"snapshot","syncId":"x","revision":1,"tasks":[{"id":"bad"}]}', '{"type":"selfDestruct"}']) {
      const e = new FrameEncoder();
      e.begin(new TextEncoder().encode(body), 200, 182);
      for (let f = e.next(); f; f = e.next()) await s.write('data', f);
    }
    await sleep(200);
    const d = await p.dump();
    expect(d.taskCount).toBe(0);
    expect(d.ok).toBe(true);
    const t0 = Date.now();
    await p.repo.create({ title: 'still works' });
    await p.synced(t0);
    expect((await p.dump()).tasks.map((t) => t.title)).toEqual(['still works']);
  });

  it('covers: the robot reports a (simulated) track, the app sends a test cover, the robot shows it', async () => {
    const r = await robot();
    const p = await phone();
    const covers = new CoverController(p.engine, { fetchFn: async () => { throw new Error('no network in tests'); }, toDataUrl: () => '', storage: null });
    await p.connect(r);
    await p.synced();
    // The emulator's music is simulated: never looked up, a test pattern goes out.
    await waitFor(async () => (await p.dump()).coverView === 'ready', 10_000);
    const d = await p.dump();
    expect(p.engine.status.nowPlaying?.simulated).toBe(true);
    expect(d.coverKey).toBe(p.engine.status.nowPlaying?.key);
    expect(d.coverPixel0).toBe(0xe73c); // test-pattern frame colour (230, 230, 230) in RGB565
    expect(covers.status.state).toBe('shown');
    expect(d.indicator).toBe('synced'); // the to-do state is untouched
  });
});
