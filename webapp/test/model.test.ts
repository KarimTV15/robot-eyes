import { describe, expect, it } from 'vitest';
import {
  cleanTitle,
  dateKey,
  dueDateToMs,
  dueState,
  isValidDate,
  matchesSearch,
  normalizeTask,
  truncateUtf8,
  validateInput,
  viewTasks,
  type Task,
} from '../src/model/task';

const base: Task = {
  id: '0b6f3c1e-5d2a-4e8f-9c1b-2a3d4e5f6a7b',
  title: 'Buy groceries',
  description: '',
  completed: false,
  priority: 'normal',
  dueDate: null,
  createdAt: 1000,
  updatedAt: 1000,
  editedAt: 1000,
  completedAt: null,
  deletedAt: null,
  revision: 1,
};
let n = 0;
const task = (p: Partial<Task>): Task => ({ ...base, id: `0b6f3c1e-5d2a-4e8f-9c1b-${String(++n).padStart(12, '0')}`, ...p });

describe('validation', () => {
  it('requires a title and cleans whitespace/control characters', () => {
    expect(() => validateInput({ title: '   ' })).toThrow(/Titel/);
    expect(validateInput({ title: '  Hello\n\tworld \u0007 ' }).title).toBe('Hello world');
    expect(cleanTitle('x'.repeat(500)).length).toBe(200);
  });
  it('checks priority and dates', () => {
    expect(() => validateInput({ title: 'a', priority: 'urgent' as never })).toThrow();
    expect(() => validateInput({ title: 'a', dueDate: '2026-02-30' })).toThrow();
    expect(validateInput({ title: 'a', dueDate: '2028-02-29' }).dueDate).toBe('2028-02-29');
    expect(isValidDate('2026-13-01')).toBe(false);
  });
});

describe('normalizeTask (invalid / old data)', () => {
  it('rejects unusable records without throwing', () => {
    for (const bad of [null, 42, 'x', {}, { id: 'nope', title: 'a' }, { id: base.id, title: '' }, { id: base.id }])
      expect(normalizeTask(bad, 5)).toBeNull();
  });
  it('repairs partial records', () => {
    const t = normalizeTask({ id: base.id, title: ' Old ', completed: 'yes', priority: 'urgent', dueDate: 'tomorrow', revision: -3 }, 777)!;
    expect(t).toMatchObject({ title: 'Old', completed: false, priority: 'normal', dueDate: null, createdAt: 777, updatedAt: 777, editedAt: 777, revision: 0, deletedAt: null });
  });
  it('converts a numeric due date from older records', () => {
    const ms = new Date(2026, 4, 17, 9).getTime();
    expect(normalizeTask({ id: base.id, title: 'x', dueDate: ms }, 1)!.dueDate).toBe('2026-05-17');
  });
});

describe('search, filter, sort', () => {
  const tasks = [
    task({ title: 'Müll rausbringen', priority: 'low' }),
    task({ title: 'Café reservieren', description: 'für Samstag', priority: 'high' }),
    task({ title: 'Steuer', completed: true, completedAt: 50 }),
    task({ title: 'Gelöscht', deletedAt: 9 }),
  ];
  it('matches umlauts and accents in both directions', () => {
    expect(matchesSearch(tasks[0], 'mull')).toBe(true);
    expect(matchesSearch(tasks[0], 'MÜLL raus')).toBe(true);
    expect(matchesSearch(tasks[1], 'cafe samstag')).toBe(true);
    expect(matchesSearch(tasks[1], 'kino')).toBe(false);
  });
  it('filters, hides tombstones and sorts active by priority', () => {
    const all = viewTasks(tasks, { filter: 'all', sort: 'smart', query: '' });
    expect(all.active.map((t) => t.title)).toEqual(['Café reservieren', 'Müll rausbringen']);
    expect(all.completed.map((t) => t.title)).toEqual(['Steuer']);
    expect(viewTasks(tasks, { filter: 'active', sort: 'title', query: '' }).completed).toEqual([]);
    expect(viewTasks(tasks, { filter: 'completed', sort: 'title', query: '' }).active).toEqual([]);
    expect(viewTasks(tasks, { filter: 'all', sort: 'title', query: 'gelöscht' }).active).toEqual([]);
  });
});

describe('robot projection helpers', () => {
  it('truncates titles at UTF-8 character boundaries', () => {
    const bytes = (s: string) => new TextEncoder().encode(s).length;
    expect(truncateUtf8('short')).toBe('short');
    for (const unit of ['a', 'ä', '€', '😀', '👩‍💻']) {
      const t = truncateUtf8(unit.repeat(130), 120);
      expect(bytes(t)).toBeLessThanOrEqual(120);
      expect(t.endsWith('…')).toBe(true);
      expect(t).not.toContain('�');
      expect(new TextDecoder('utf-8', { fatal: true }).decode(new TextEncoder().encode(t))).toBe(t);
    }
  });
  it('maps due dates to local noon and classifies them', () => {
    const ms = dueDateToMs('2026-03-29'); // DST switch day in Europe
    expect(dateKey(new Date(ms))).toBe('2026-03-29');
    expect(new Date(ms).getHours()).toBe(12);
    const now = new Date(2026, 5, 10, 8).getTime();
    expect(dueState({ dueDate: '2026-06-09', completed: false }, now)).toBe('overdue');
    expect(dueState({ dueDate: '2026-06-10', completed: false }, now)).toBe('today');
    expect(dueState({ dueDate: '2026-06-11', completed: false }, now)).toBe('tomorrow');
    expect(dueState({ dueDate: '2026-06-14', completed: false }, now)).toBe('soon');
    expect(dueState({ dueDate: '2026-07-14', completed: false }, now)).toBe('later');
  });
});
