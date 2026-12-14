import { useCallback, useMemo, useState } from 'react';
import { counts, viewTasks, type Filter, type SortKey, type Task } from '../model/task';
import type { SyncStatus } from '../sync/engine';
import type { ConnectionState } from '../sync/connection';
import { relativeTime, syncLabel } from './syncLabel';
import { IconPlus, IconSearch, IconX } from './icons';
import { TaskRow } from './TaskRow';
import { useTick } from './hooks';

const SORT_LABEL: Record<SortKey, string> = {
  smart: 'Smart',
  due: 'Due date',
  priority: 'Priority',
  created: 'Newest',
  title: 'A–Z',
};

const VIEW_KEY = 'robot-tasks.view.v1';

function loadView(): { filter: Filter; sort: SortKey } {
  try {
    const v = JSON.parse(localStorage.getItem(VIEW_KEY) ?? 'null');
    if (v && ['active', 'completed', 'all'].includes(v.filter) && v.sort in SORT_LABEL) return v;
  } catch {
    /* ignore */
  }
  return { filter: 'all', sort: 'smart' };
}

export function TasksScreen(props: {
  tasks: Task[];
  loaded: boolean;
  sync: SyncStatus;
  conn: ConnectionState;
  onToggle: (t: Task) => void;
  onOpen: (t: Task) => void;
  onNew: () => void;
  onShowRobot: () => void;
}) {
  const now = useTick();
  const [view, setView] = useState(loadView);
  const [query, setQuery] = useState('');
  const setAndKeep = useCallback((v: { filter: Filter; sort: SortKey }) => {
    setView(v);
    try {
      localStorage.setItem(VIEW_KEY, JSON.stringify(v));
    } catch {
      /* ignore */
    }
  }, []);

  const c = useMemo(() => counts(props.tasks), [props.tasks]);
  const { active, completed } = useMemo(() => viewTasks(props.tasks, { ...view, query }), [props.tasks, view, query]);
  const pill = syncLabel(props.sync, props.conn);
  const lastSync = props.sync.lastSyncAt ?? null;

  const subtitle =
    c.active === 0 && c.completed === 0
      ? 'Nothing planned yet'
      : `${c.active} active · ${c.completed} completed`;

  return (
    <>
      <header className="header">
        <div>
          <h1>My Tasks</h1>
          <div className="sub" data-testid="counts">
            {subtitle}
          </div>
        </div>
        <button className="sync-pill" data-tone={pill.tone} onClick={props.onShowRobot} aria-label={`Robot: ${pill.text}. Open robot connection`}>
          <span className="dot" />
          {pill.text}
          {props.sync.session?.kind === 'simulator' && <span className="sim-badge">Sim</span>}
        </button>
      </header>
      {lastSync && (
        <p className="hint" style={{ margin: '-8px 6px 14px' }}>
          Robot last synced {relativeTime(lastSync, now)}
          {props.sync.limitedTo ? ` · robot shows ${props.sync.limitedTo} tasks` : ''}
        </p>
      )}

      <div className="search">
        <IconSearch className="lead" size={18} />
        <input
          type="search"
          placeholder="Search"
          aria-label="Search tasks"
          value={query}
          onChange={(e) => setQuery(e.target.value)}
        />
        {query && (
          <button className="clear" onClick={() => setQuery('')} aria-label="Clear search">
            <IconX size={16} />
          </button>
        )}
      </div>

      <div className="toolbar">
        <div className="segmented" role="group" aria-label="Filter">
          {(['all', 'active', 'completed'] as Filter[]).map((f) => (
            <button key={f} aria-pressed={view.filter === f} onClick={() => setAndKeep({ ...view, filter: f })}>
              {f === 'all' ? 'All' : f === 'active' ? 'Active' : 'Done'}
              <span className="count">{f === 'all' ? c.active + c.completed : f === 'active' ? c.active : c.completed}</span>
            </button>
          ))}
        </div>
        <select
          className="sort-select"
          aria-label="Sort"
          value={view.sort}
          onChange={(e) => setAndKeep({ ...view, sort: e.target.value as SortKey })}
        >
          {(Object.keys(SORT_LABEL) as SortKey[]).map((k) => (
            <option key={k} value={k}>
              {SORT_LABEL[k]}
            </option>
          ))}
        </select>
      </div>

      {props.loaded && active.length === 0 && completed.length === 0 && (
        <Empty query={query} filter={view.filter} total={c.active + c.completed} />
      )}

      {active.length > 0 && (
        <ul className="task-list" aria-label="Active tasks">
          {active.map((t) => (
            <TaskRow key={t.id} task={t} now={now} onToggle={props.onToggle} onOpen={props.onOpen} />
          ))}
        </ul>
      )}

      {completed.length > 0 && (
        <>
          <div className="section-title">
            <span>Completed</span>
            <span>{completed.length}</span>
          </div>
          <ul className="task-list" aria-label="Completed tasks">
            {completed.map((t) => (
              <TaskRow key={t.id} task={t} now={now} onToggle={props.onToggle} onOpen={props.onOpen} />
            ))}
          </ul>
        </>
      )}

      <button className="fab" onClick={props.onNew} aria-label="Add task">
        <IconPlus size={28} />
      </button>
    </>
  );
}

function Empty(props: { query: string; filter: Filter; total: number }) {
  let title = 'All clear';
  let text = 'Tap + to add your first task. It will show up on your robot too.';
  if (props.query) {
    title = 'No matches';
    text = `Nothing matches "${props.query}".`;
  } else if (props.total > 0 && props.filter === 'active') {
    title = 'Everything done';
    text = 'No open tasks. Enjoy the moment.';
  } else if (props.total > 0 && props.filter === 'completed') {
    title = 'Nothing completed yet';
    text = 'Completed tasks appear here.';
  }
  return (
    <div className="empty">
      <div className="art" aria-hidden="true">
        <span />
        <span />
      </div>
      <h2>{title}</h2>
      <p>{text}</p>
    </div>
  );
}
