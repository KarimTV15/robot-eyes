// Task data model (schema version 2), see WEBAPP_SETUP.md "Data model".
import { LIMITS } from '../protocol/generated';

export type Priority = 'low' | 'normal' | 'high';
export const PRIORITIES: readonly Priority[] = ['low', 'normal', 'high'];

export interface Task {
  /** Stable unique id (UUID v4). */
  id: string;
  title: string;
  description: string;
  completed: boolean;
  priority: Priority;
  /** Local calendar date 'YYYY-MM-DD' or null. */
  dueDate: string | null;
  /** Unix ms. */
  createdAt: number;
  /** Last change of any kind (phone edit or accepted robot toggle). */
  updatedAt: number;
  /** Last edit made in this app. Robot toggles keep it: conflict base (BLE_PROTOCOL.md section 8). */
  editedAt: number;
  completedAt: number | null;
  /** Tombstone: deleted tasks stay until every robot has seen the deletion. */
  deletedAt: number | null;
  /** Local change counter value of the last change (delta sync). */
  revision: number;
}

export const MAX_TITLE_CHARS = 200;
export const MAX_DESCRIPTION_CHARS = 2000;

export interface TaskInput {
  title: string;
  description?: string;
  priority?: Priority;
  dueDate?: string | null;
}

const UUID_RE = /^[0-9a-f]{8}-[0-9a-f]{4}-[1-8][0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/;
const DATE_RE = /^(\d{4})-(\d{2})-(\d{2})$/;

export function isUuid(s: unknown): s is string {
  return typeof s === 'string' && UUID_RE.test(s);
}

export function newId(): string {
  if (typeof crypto !== 'undefined' && typeof crypto.randomUUID === 'function') return crypto.randomUUID();
  const b = new Uint8Array(16);
  crypto.getRandomValues(b);
  b[6] = (b[6] & 0x0f) | 0x40;
  b[8] = (b[8] & 0x3f) | 0x80;
  const h = [...b].map((x) => x.toString(16).padStart(2, '0')).join('');
  return `${h.slice(0, 8)}-${h.slice(8, 12)}-${h.slice(12, 16)}-${h.slice(16, 20)}-${h.slice(20)}`;
}

export function isValidDate(s: unknown): s is string {
  if (typeof s !== 'string') return false;
  const m = DATE_RE.exec(s);
  if (!m) return false;
  const d = new Date(Number(m[1]), Number(m[2]) - 1, Number(m[3]));
  return d.getFullYear() === Number(m[1]) && d.getMonth() === Number(m[2]) - 1 && d.getDate() === Number(m[3]);
}

/** Collapses whitespace and strips control characters. */
export function cleanTitle(s: string): string {
  return s
    .replace(/[\u0000-\u001f\u007f]/g, ' ')
    .replace(/\s+/g, ' ')
    .trim()
    .slice(0, MAX_TITLE_CHARS);
}

export function cleanDescription(s: string): string {
  return s.replace(/[\u0000-\u0008\u000b\u000c\u000e-\u001f\u007f]/g, '').trim().slice(0, MAX_DESCRIPTION_CHARS);
}

export class ValidationError extends Error {}

export function validateInput(input: TaskInput): Required<TaskInput> {
  const title = cleanTitle(input.title ?? '');
  if (!title) throw new ValidationError('Bitte gib einen Titel ein.');
  const priority = input.priority ?? 'normal';
  if (!PRIORITIES.includes(priority)) throw new ValidationError('Unbekannte Priorität.');
  const dueDate = input.dueDate ?? null;
  if (dueDate !== null && !isValidDate(dueDate)) throw new ValidationError('Ungültiges Fälligkeitsdatum.');
  return { title, description: cleanDescription(input.description ?? ''), priority, dueDate };
}

const num = (v: unknown, fallback: number): number => (typeof v === 'number' && Number.isFinite(v) ? v : fallback);
const numOrNull = (v: unknown): number | null => (typeof v === 'number' && Number.isFinite(v) && v > 0 ? v : null);

/**
 * Turns anything read from storage (older schema, manual edits, corruption)
 * into a valid Task, or null if it cannot be salvaged. Never throws.
 */
export function normalizeTask(raw: unknown, now: number): Task | null {
  if (!raw || typeof raw !== 'object') return null;
  const r = raw as Record<string, unknown>;
  if (!isUuid(r.id)) return null;
  const title = typeof r.title === 'string' ? cleanTitle(r.title) : '';
  if (!title) return null;
  const createdAt = num(r.createdAt, now);
  const updatedAt = num(r.updatedAt, createdAt);
  let dueDate: string | null = null;
  if (isValidDate(r.dueDate)) dueDate = r.dueDate;
  else if (typeof r.dueDate === 'number' && Number.isFinite(r.dueDate)) dueDate = dateKey(new Date(r.dueDate));
  const completed = r.completed === true;
  return {
    id: r.id,
    title,
    description: typeof r.description === 'string' ? cleanDescription(r.description) : '',
    completed,
    priority: PRIORITIES.includes(r.priority as Priority) ? (r.priority as Priority) : 'normal',
    dueDate,
    createdAt,
    updatedAt,
    editedAt: num(r.editedAt, updatedAt),
    completedAt: completed ? numOrNull(r.completedAt) ?? updatedAt : null,
    deletedAt: numOrNull(r.deletedAt),
    revision: Math.max(0, Math.floor(num(r.revision, 0))),
  };
}

// ---------------------------------------------------------------- dates ---

export function dateKey(d: Date): string {
  return `${d.getFullYear()}-${String(d.getMonth() + 1).padStart(2, '0')}-${String(d.getDate()).padStart(2, '0')}`;
}

export function todayKey(now = Date.now()): string {
  return dateKey(new Date(now));
}

/** 'YYYY-MM-DD' -> unix ms at local noon (safe against DST and robot rounding). */
export function dueDateToMs(due: string): number {
  const m = DATE_RE.exec(due)!;
  return new Date(Number(m[1]), Number(m[2]) - 1, Number(m[3]), 12, 0, 0).getTime();
}

export type DueState = 'overdue' | 'today' | 'tomorrow' | 'soon' | 'later' | null;

export function dueState(t: Pick<Task, 'dueDate' | 'completed'>, now = Date.now()): DueState {
  if (!t.dueDate) return null;
  const today = todayKey(now);
  if (t.dueDate < today) return t.completed ? 'later' : 'overdue';
  if (t.dueDate === today) return 'today';
  const tomorrow = todayKey(now + 86_400_000);
  if (t.dueDate === tomorrow) return 'tomorrow';
  const week = todayKey(now + 6 * 86_400_000);
  return t.dueDate <= week ? 'soon' : 'later';
}

const WEEKDAYS_DE = ['Sonntag', 'Montag', 'Dienstag', 'Mittwoch', 'Donnerstag', 'Freitag', 'Samstag'];
const pad2 = (n: number) => String(n).padStart(2, '0');

/** German date, DD.MM.YYYY (independent of the browser's locale). */
export function formatDate(ms: number): string {
  const d = new Date(ms);
  return `${pad2(d.getDate())}.${pad2(d.getMonth() + 1)}.${d.getFullYear()}`;
}

/** German date and time, "DD.MM.YYYY, HH:MM". */
export function formatDateTime(ms: number): string {
  const d = new Date(ms);
  return `${formatDate(ms)}, ${pad2(d.getHours())}:${pad2(d.getMinutes())}`;
}

/** Due date for the UI: Heute, Morgen, a weekday within the week, else DD.MM.YYYY. */
export function formatDue(due: string, now = Date.now()): string {
  const s = dueState({ dueDate: due, completed: false }, now);
  if (s === 'today') return 'Heute';
  if (s === 'tomorrow') return 'Morgen';
  const ms = dueDateToMs(due);
  if (s === 'soon') return WEEKDAYS_DE[new Date(ms).getDay()];
  return formatDate(ms);
}

// ------------------------------------------------- search, filter, sort ---

export type Filter = 'active' | 'completed' | 'all';
export type SortKey = 'smart' | 'due' | 'priority' | 'created' | 'title';

const PRIO_RANK: Record<Priority, number> = { high: 0, normal: 1, low: 2 };

function cmpSmart(a: Task, b: Task): number {
  // Overdue/due first, then priority, then due date, then newest.
  const ad = a.dueDate ?? '9999-99-99';
  const bd = b.dueDate ?? '9999-99-99';
  const today = todayKey();
  const aUrgent = ad <= today ? 0 : 1;
  const bUrgent = bd <= today ? 0 : 1;
  return aUrgent - bUrgent || PRIO_RANK[a.priority] - PRIO_RANK[b.priority] || ad.localeCompare(bd) || b.createdAt - a.createdAt;
}

const comparators: Record<SortKey, (a: Task, b: Task) => number> = {
  smart: cmpSmart,
  due: (a, b) => (a.dueDate ?? '9999-99-99').localeCompare(b.dueDate ?? '9999-99-99') || PRIO_RANK[a.priority] - PRIO_RANK[b.priority],
  priority: (a, b) => PRIO_RANK[a.priority] - PRIO_RANK[b.priority] || (a.dueDate ?? '9999').localeCompare(b.dueDate ?? '9999'),
  created: (a, b) => b.createdAt - a.createdAt,
  title: (a, b) => a.title.localeCompare(b.title, undefined, { sensitivity: 'base', numeric: true }),
};

export function normalizeSearch(s: string): string {
  return s.normalize('NFKD').replace(/[̀-ͯ]/g, '').toLowerCase().trim();
}

export function matchesSearch(t: Task, query: string): boolean {
  const q = normalizeSearch(query);
  if (!q) return true;
  const hay = normalizeSearch(`${t.title} ${t.description}`);
  return q.split(/\s+/).every((word) => hay.includes(word));
}

export interface ViewOptions {
  filter: Filter;
  sort: SortKey;
  query: string;
}

/** Visible tasks: active ones sorted by `sort`, completed ones newest first. */
export function viewTasks(all: Task[], o: ViewOptions): { active: Task[]; completed: Task[] } {
  const live = all.filter((t) => t.deletedAt === null && matchesSearch(t, o.query));
  const active = o.filter === 'completed' ? [] : live.filter((t) => !t.completed).sort(comparators[o.sort]);
  const completed =
    o.filter === 'active'
      ? []
      : live
          .filter((t) => t.completed)
          .sort((a, b) => (o.sort === 'title' ? comparators.title(a, b) : (b.completedAt ?? b.updatedAt) - (a.completedAt ?? a.updatedAt)));
  return { active, completed };
}

export function counts(all: Task[]): { active: number; completed: number } {
  let active = 0;
  let completed = 0;
  for (const t of all) {
    if (t.deletedAt !== null) continue;
    if (t.completed) completed++;
    else active++;
  }
  return { active, completed };
}

// ------------------------------------------------- robot projection ---

/** Truncates to at most maxBytes UTF-8 bytes without splitting a character. */
export function truncateUtf8(s: string, maxBytes: number = LIMITS.maxTitleBytes): string {
  const enc = new TextEncoder();
  if (enc.encode(s).length <= maxBytes) return s;
  let out = '';
  let bytes = 0;
  const ell = 3; // "…"
  for (const ch of s) {
    const n = enc.encode(ch).length;
    if (bytes + n + ell > maxBytes) break;
    out += ch;
    bytes += n;
  }
  return out.trimEnd() + '…';
}
