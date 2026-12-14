import { useEffect, useState } from 'react';
import type { TaskRepository } from '../db/repository';
import type { Task } from '../model/task';
import type { SyncEngine, SyncStatus } from '../sync/engine';
import type { ConnectionManager, ConnectionState } from '../sync/connection';

/** All tasks (incl. tombstones), re-read after every change. */
export function useTasks(repo: TaskRepository): { tasks: Task[]; loaded: boolean; error: string | null } {
  const [state, setState] = useState<{ tasks: Task[]; loaded: boolean; error: string | null }>({ tasks: [], loaded: false, error: null });
  useEffect(() => {
    let alive = true;
    const load = () =>
      repo
        .all()
        .then((tasks) => alive && setState({ tasks, loaded: true, error: null }))
        .catch((e: Error) => alive && setState((s) => ({ ...s, loaded: true, error: e.message })));
    void load();
    const off = repo.subscribe(load);
    return () => {
      alive = false;
      off();
    };
  }, [repo]);
  return state;
}

export function useSyncStatus(engine: SyncEngine): SyncStatus {
  const [s, setS] = useState(engine.status);
  useEffect(() => engine.subscribe(setS), [engine]);
  return s;
}

export function useConnection(manager: ConnectionManager): ConnectionState {
  const [s, setS] = useState(manager.state);
  useEffect(() => manager.subscribe(setS), [manager]);
  return s;
}

/** Re-renders every `ms` so relative times ("2 min ago") stay fresh. */
export function useTick(ms = 30_000): number {
  const [t, setT] = useState(Date.now());
  useEffect(() => {
    const id = setInterval(() => setT(Date.now()), ms);
    return () => clearInterval(id);
  }, [ms]);
  return t;
}
