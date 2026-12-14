import { useEffect, useState } from 'react';
import type { RobotRecord, TaskRepository } from '../db/repository';
import type { ConnectionManager } from '../sync/connection';
import { ConfirmDialog } from './common';
import { relativeTime } from './syncLabel';

declare const __APP_VERSION__: string;

export function SettingsScreen(props: { repo: TaskRepository; manager: ConnectionManager; completedCount: number; onToast: (t: string) => void }) {
  const { repo } = props;
  const [stats, setStats] = useState<{ tasks: number; tombstones: number; revision: number } | null>(null);
  const [robots, setRobots] = useState<RobotRecord[]>([]);
  const [storage, setStorage] = useState<{ persisted: boolean | null; usage: number | null }>({ persisted: null, usage: null });
  const [confirm, setConfirm] = useState<null | 'completed' | { forget: RobotRecord }>(null);

  useEffect(() => {
    const load = () => {
      void repo.stats().then(setStats);
      void repo.robots().then(setRobots);
    };
    load();
    const off = repo.subscribe(load);
    void (async () => {
      const persisted = (await navigator.storage?.persisted?.()) ?? null;
      const est = await navigator.storage?.estimate?.();
      setStorage({ persisted, usage: est?.usage ?? null });
    })().catch(() => undefined);
    return () => {
      off();
    };
  }, [repo]);

  const requestPersist = async () => {
    const ok = (await navigator.storage?.persist?.()) ?? false;
    setStorage((s) => ({ ...s, persisted: ok }));
    props.onToast(ok ? 'Storage is now persistent.' : 'The browser decides about persistence (installed apps keep their data).');
  };

  return (
    <>
      <header className="header">
        <div>
          <h1>Settings</h1>
          <div className="sub">Robot Tasks {typeof __APP_VERSION__ === 'string' ? __APP_VERSION__ : ''}</div>
        </div>
      </header>

      <section className="card">
        <h3>Your data</h3>
        <dl className="rows">
          <div>
            <dt>Tasks on this phone</dt>
            <dd>{stats?.tasks ?? '…'}</dd>
          </div>
          <div>
            <dt>Change counter</dt>
            <dd>{stats?.revision ?? '…'}</dd>
          </div>
          <div>
            <dt>Deleted (kept until robots saw it)</dt>
            <dd>{stats?.tombstones ?? '…'}</dd>
          </div>
          <div>
            <dt>Storage</dt>
            <dd>
              {storage.usage !== null ? `${Math.round(storage.usage / 1024)} KB` : '—'}
              {storage.persisted === true ? ' · persistent' : ''}
            </dd>
          </div>
        </dl>
        <p className="hint" style={{ fontSize: 13, lineHeight: 1.5 }}>
          Tasks are stored only on this device (IndexedDB) and on your robot. No account, no server, no analytics.
        </p>
        {storage.persisted === false && (
          <button className="btn secondary" onClick={requestPersist}>
            Protect storage from cleanup
          </button>
        )}
        <button className="btn danger" disabled={props.completedCount === 0} onClick={() => setConfirm('completed')}>
          Delete completed tasks ({props.completedCount})
        </button>
      </section>

      <section className="card">
        <h3>Robots</h3>
        {robots.length === 0 && <p className="hint">No robot has synced yet.</p>}
        <dl className="rows">
          {robots.map((r) => (
            <div key={r.storeId}>
              <dt>
                {r.name}
                {r.simulator && <span className="sim-badge">Sim</span>}
                <br />
                <span className="mono" style={{ color: 'var(--text-3)' }}>
                  {r.storeId}
                </span>
              </dt>
              <dd>
                {relativeTime(r.lastSyncAt)}
                <br />
                <button className="text-btn" style={{ fontSize: 14, height: 28 }} onClick={() => setConfirm({ forget: r })}>
                  Forget
                </button>
              </dd>
            </div>
          ))}
        </dl>
      </section>

      <section className="card">
        <h3>About</h3>
        <p className="hint" style={{ margin: 0, fontSize: 14, lineHeight: 1.55 }}>
          Robot Tasks is the companion app of the Robot Eyes desk robot. On iPhone, Bluetooth needs the Bluefy browser
          (Safari has no Web Bluetooth). Add the page to the home screen for an app-like window; it then also works
          offline.
        </p>
      </section>

      {confirm === 'completed' && (
        <ConfirmDialog
          title="Delete completed tasks?"
          message={`${props.completedCount} completed task(s) will be removed from this phone and the robot.`}
          confirmLabel="Delete"
          onCancel={() => setConfirm(null)}
          onConfirm={async () => {
            setConfirm(null);
            const n = await repo.removeCompleted();
            props.onToast(`${n} task(s) deleted.`);
          }}
        />
      )}
      {confirm && typeof confirm === 'object' && (
        <ConfirmDialog
          title="Forget this robot?"
          message="Its sync record is removed. The next connection sends the complete list again. Tasks are not deleted."
          confirmLabel="Forget"
          onCancel={() => setConfirm(null)}
          onConfirm={async () => {
            const r = confirm.forget;
            setConfirm(null);
            await repo.forgetRobot(r.storeId);
            if (props.manager.state.device?.name === r.name) await props.manager.forget();
          }}
        />
      )}
    </>
  );
}
