import { afterEach, describe, expect, it } from 'vitest';
import { IDBFactory } from 'fake-indexeddb';
import { DB_VERSION, TOMBSTONE_MIN_AGE_MS, TaskRepository } from '../src/db/repository';

let now = 1_800_000_000_000;
const clock = () => now;
let open: TaskRepository[] = [];

async function repoOn(factory: IDBFactory, name = 'test-db') {
  const r = await TaskRepository.open({ factory, name, now: clock });
  open.push(r);
  return r;
}

afterEach(() => {
  for (const r of open) r.close();
  open = [];
});

describe('TaskRepository', () => {
  it('creates, edits, completes, reopens and deletes tasks with revisions', async () => {
    const repo = await repoOn(new IDBFactory());
    const meta0 = await repo.syncMeta();
    expect(meta0.revision).toBe(0);
    expect(meta0.syncId).toMatch(/^[0-9a-f-]{36}$/);

    const a = await repo.create({ title: 'Test the robot', priority: 'high', description: 'first', dueDate: '2026-12-24' });
    expect(a).toMatchObject({ title: 'Test the robot', priority: 'high', completed: false, revision: 1, createdAt: now, editedAt: now });
    now += 10;
    const b = await repo.update(a.id, { title: 'Test the robot twice', priority: 'low', dueDate: null });
    expect(b).toMatchObject({ title: 'Test the robot twice', priority: 'low', dueDate: null, revision: 2, createdAt: a.createdAt, editedAt: now });
    now += 10;
    const c = await repo.setCompleted(a.id, true);
    expect(c).toMatchObject({ completed: true, completedAt: now, revision: 3 });
    expect(await repo.setCompleted(a.id, true)).toMatchObject({ revision: 3 }); // no-op keeps revision
    now += 10;
    const d = await repo.setCompleted(a.id, false);
    expect(d).toMatchObject({ completed: false, completedAt: null, revision: 4 });
    now += 10;
    await repo.remove(a.id);
    const tomb = await repo.get(a.id);
    expect(tomb).toMatchObject({ deletedAt: now, revision: 5 });
    await expect(repo.update(a.id, { title: 'x' })).rejects.toThrow(/existiert nicht mehr/);
    const r = await repo.restore(a.id);
    expect(r).toMatchObject({ deletedAt: null, revision: 6 });
    expect((await repo.syncMeta()).revision).toBe(6);
  });

  it('rejects invalid input without writing', async () => {
    const repo = await repoOn(new IDBFactory());
    await expect(repo.create({ title: ' ' })).rejects.toThrow();
    await expect(repo.create({ title: 'x', dueDate: '31.12.2026' })).rejects.toThrow();
    expect(await repo.all()).toEqual([]);
    expect((await repo.syncMeta()).revision).toBe(0);
  });

  it('persists across closing and reopening (app restart)', async () => {
    const factory = new IDBFactory();
    const r1 = await repoOn(factory, 'persist');
    await r1.create({ title: 'Ä Ö Ü ß 😀 survives' });
    const meta1 = await r1.syncMeta();
    r1.close();
    open = [];
    const r2 = await repoOn(factory, 'persist');
    const all = await r2.all();
    expect(all.map((t) => t.title)).toEqual(['Ä Ö Ü ß 😀 survives']);
    expect(await r2.syncMeta()).toEqual(meta1); // same syncId -> robot gets a delta, not a snapshot
  });

  it('migrates a schema-1 database and drops unreadable records', async () => {
    const factory = new IDBFactory();
    await new Promise<void>((resolve, reject) => {
      const req = factory.open('legacy', 1);
      req.onupgradeneeded = () => {
        const s = req.result.createObjectStore('tasks', { keyPath: 'id' });
        s.put({ id: '11111111-1111-4111-8111-111111111111', title: 'Old task', completed: true, updatedAt: 5, dueDate: new Date(2026, 0, 2, 9).getTime() });
        s.put({ id: '22222222-2222-4222-8222-222222222222', title: 'Second', priority: 'high' });
        s.put({ id: 'broken', title: 42 });
      };
      req.onsuccess = () => {
        req.result.close();
        resolve();
      };
      req.onerror = () => reject(req.error);
    });
    const repo = await repoOn(factory, 'legacy');
    const all = (await repo.all()).sort((x, y) => x.title.localeCompare(y.title));
    expect(all).toHaveLength(2);
    expect(all[0]).toMatchObject({ title: 'Old task', completed: true, completedAt: 5, dueDate: '2026-01-02', editedAt: 5 });
    expect(all[1]).toMatchObject({ title: 'Second', priority: 'high' });
    expect(all.map((t) => t.revision).sort()).toEqual([1, 2]);
    expect((await repo.syncMeta()).revision).toBe(2);
    expect(DB_VERSION).toBe(2);
  });

  it('applies robot toggles only when the task was not edited meanwhile', async () => {
    const repo = await repoOn(new IDBFactory());
    const a = await repo.create({ title: 'A' });
    const b = await repo.create({ title: 'B' });
    const c = await repo.create({ title: 'C' });
    now += 100;
    await repo.update(b.id, { title: 'B edited on the phone' }); // newer edit -> robot change loses
    await repo.remove(c.id);
    const revBefore = (await repo.syncMeta()).revision;
    const res = await repo.applyRobotChanges([
      { seq: 1, id: a.id, completed: true, changedAt: now - 50, baseEditedAt: a.editedAt },
      { seq: 2, id: b.id, completed: true, changedAt: now - 50, baseEditedAt: b.editedAt },
      { seq: 3, id: c.id, completed: true, changedAt: now - 50, baseEditedAt: c.editedAt },
      { seq: 4, id: '33333333-3333-4333-8333-333333333333', completed: true, changedAt: 1, baseEditedAt: 1 },
    ]);
    expect(res.map((r) => r.applied)).toEqual([true, false, false, false]);
    const a2 = (await repo.get(a.id))!;
    expect(a2.completed).toBe(true);
    expect(a2.editedAt).toBe(a.editedAt); // robot changes keep the conflict base
    expect(a2.updatedAt).toBeGreaterThan(a.updatedAt);
    const b2 = (await repo.get(b.id))!;
    expect(b2.completed).toBe(false);
    expect(b2.revision).toBeGreaterThan(revBefore); // re-sent to correct the robot
    // A second toggle on the robot with the same base still applies (chained robot changes).
    const again = await repo.applyRobotChanges([{ seq: 5, id: a.id, completed: false, changedAt: now, baseEditedAt: a.editedAt }]);
    expect(again[0].applied).toBe(true);
    expect((await repo.get(a.id))!.completed).toBe(false);
  });

  it('keeps tombstones until every robot confirmed them and they are old', async () => {
    const repo = await repoOn(new IDBFactory());
    const t = await repo.create({ title: 'gone' });
    await repo.remove(t.id);
    const rev = (await repo.syncMeta()).revision;
    await repo.saveRobot({ storeId: 'aaaaaaaaaaaaaaaa', name: 'R1', firmware: '1', simulator: true, ackedRevision: rev, robotSyncId: 'x', lastSyncAt: now });
    await repo.saveRobot({ storeId: 'bbbbbbbbbbbbbbbb', name: 'R2', firmware: '1', simulator: true, ackedRevision: rev - 1, robotSyncId: 'x', lastSyncAt: now });
    now += TOMBSTONE_MIN_AGE_MS + 10;
    expect(await repo.compactTombstones()).toBe(0); // R2 has not seen the deletion
    await repo.forgetRobot('bbbbbbbbbbbbbbbb');
    expect(await repo.compactTombstones()).toBe(1);
    expect(await repo.get(t.id)).toBeUndefined();
  });

  it('deletes completed tasks in one step and notifies listeners', async () => {
    const repo = await repoOn(new IDBFactory());
    let calls = 0;
    repo.subscribe(() => calls++);
    const x = await repo.create({ title: 'x' });
    await repo.create({ title: 'y' });
    await repo.setCompleted(x.id, true);
    expect(await repo.removeCompleted()).toBe(1);
    expect((await repo.all()).filter((t) => t.deletedAt === null).map((t) => t.title)).toEqual(['y']);
    expect(calls).toBe(4);
  });
});
