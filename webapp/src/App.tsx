import { useCallback, useMemo, useState } from 'react';
import type { TaskRepository } from './db/repository';
import { counts, type Task, type TaskInput } from './model/task';
import type { SyncEngine } from './sync/engine';
import type { ConnectionManager } from './sync/connection';
import type { CoverController } from './media/coverSync';
import { useConnection, useSyncStatus, useTasks } from './ui/hooks';
import { TasksScreen } from './ui/TasksScreen';
import { TaskEditor } from './ui/TaskEditor';
import { RobotScreen } from './ui/RobotScreen';
import { SettingsScreen } from './ui/SettingsScreen';
import { Toast } from './ui/common';
import { IconGear, IconList, IconRobot } from './ui/icons';

type Tab = 'tasks' | 'robot' | 'settings';

export interface Services {
  repo: TaskRepository;
  engine: SyncEngine;
  manager: ConnectionManager;
  /** Album covers for the robot (optional; tests run without). */
  covers?: CoverController;
}

export function App({ repo, engine, manager, covers }: Services) {
  const { tasks, loaded, error } = useTasks(repo);
  const sync = useSyncStatus(engine);
  const conn = useConnection(manager);
  const [tab, setTab] = useState<Tab>('tasks');
  const [editing, setEditing] = useState<Task | 'new' | null>(null);
  const [toast, setToast] = useState<{ text: string; action?: { label: string; run: () => void } } | null>(null);
  const c = useMemo(() => counts(tasks), [tasks]);

  const report = useCallback((e: unknown) => setToast({ text: (e as Error).message || 'Etwas ist schiefgelaufen.' }), []);

  const onToggle = useCallback(
    (t: Task) => {
      repo.setCompleted(t.id, !t.completed).catch(report);
    },
    [repo, report],
  );
  const onOpen = useCallback((t: Task) => setEditing(t), []);
  const hideToast = useCallback(() => setToast(null), []);

  const save = async (input: TaskInput) => {
    if (editing === 'new') await repo.create(input);
    else if (editing) await repo.update(editing.id, input);
  };
  const remove = async () => {
    if (!editing || editing === 'new') return;
    const id = editing.id;
    const title = editing.title;
    await repo.remove(id);
    setToast({ text: `„${title.length > 28 ? title.slice(0, 27) + '…' : title}“ gelöscht`, action: { label: 'Rückgängig', run: () => void repo.restore(id).catch(report) } });
  };

  return (
    <div className="app">
      {error && <div className="notice error">Speicherproblem: {error}</div>}
      {tab === 'tasks' && (
        <TasksScreen
          tasks={tasks}
          loaded={loaded}
          sync={sync}
          conn={conn}
          onToggle={onToggle}
          onOpen={onOpen}
          onNew={() => setEditing('new')}
          onShowRobot={() => setTab('robot')}
        />
      )}
      {tab === 'robot' && <RobotScreen sync={sync} conn={conn} manager={manager} engine={engine} covers={covers} />}
      {tab === 'settings' && <SettingsScreen repo={repo} manager={manager} completedCount={c.completed} onToast={(text) => setToast({ text })} />}

      {editing && (
        <TaskEditor
          key={editing === 'new' ? 'new' : editing.id}
          task={editing === 'new' ? null : editing}
          onSave={save}
          onDelete={editing === 'new' ? undefined : remove}
          onClose={() => setEditing(null)}
        />
      )}
      {toast && <Toast text={toast.text} action={toast.action} onDone={hideToast} />}

      <nav className="tabbar" aria-label="Hauptnavigation">
        <button aria-current={tab === 'tasks' ? 'page' : undefined} onClick={() => setTab('tasks')}>
          <IconList />
          Aufgaben
        </button>
        <button aria-current={tab === 'robot' ? 'page' : undefined} onClick={() => setTab('robot')}>
          <IconRobot />
          Roboter
        </button>
        <button aria-current={tab === 'settings' ? 'page' : undefined} onClick={() => setTab('settings')}>
          <IconGear />
          Einstellungen
        </button>
      </nav>
    </div>
  );
}
