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
    props.onToast(ok ? 'Der Speicher ist jetzt dauerhaft geschützt.' : 'Der Browser entscheidet selbst darüber (installierte Apps behalten ihre Daten).');
  };

  return (
    <>
      <header className="header">
        <div>
          <h1>Einstellungen</h1>
          <div className="sub">Robot Tasks {typeof __APP_VERSION__ === 'string' ? __APP_VERSION__ : ''}</div>
        </div>
      </header>

      <section className="card">
        <h3>Deine Daten</h3>
        <dl className="rows">
          <div>
            <dt>Aufgaben auf diesem iPhone</dt>
            <dd>{stats?.tasks ?? '…'}</dd>
          </div>
          <div>
            <dt>Änderungszähler</dt>
            <dd>{stats?.revision ?? '…'}</dd>
          </div>
          <div>
            <dt>Gelöscht (bis der Roboter es weiß)</dt>
            <dd>{stats?.tombstones ?? '…'}</dd>
          </div>
          <div>
            <dt>Speicher</dt>
            <dd>
              {storage.usage !== null ? `${Math.round(storage.usage / 1024)} KB` : '—'}
              {storage.persisted === true ? ' · dauerhaft' : ''}
            </dd>
          </div>
        </dl>
        <p className="hint" style={{ fontSize: 13, lineHeight: 1.5 }}>
          Aufgaben werden nur auf diesem Gerät (IndexedDB) und auf deinem Roboter gespeichert. Kein Konto, kein Server, keine Analyse.
        </p>
        {storage.persisted === false && (
          <button className="btn secondary" onClick={requestPersist}>
            Speicher vor dem Aufräumen schützen
          </button>
        )}
        <button className="btn danger" disabled={props.completedCount === 0} onClick={() => setConfirm('completed')}>
          Erledigte Aufgaben löschen ({props.completedCount})
        </button>
      </section>

      <section className="card">
        <h3>Roboter</h3>
        {robots.length === 0 && <p className="hint">Noch kein Roboter synchronisiert.</p>}
        <dl className="rows">
          {robots.map((r) => (
            <div key={r.storeId}>
              <dt>
                {r.name}
                {r.simulator && <span className="sim-badge">Simulation</span>}
                <br />
                <span className="mono" style={{ color: 'var(--text-3)' }}>
                  {r.storeId}
                </span>
              </dt>
              <dd>
                {relativeTime(r.lastSyncAt)}
                <br />
                <button className="text-btn" style={{ fontSize: 14, height: 28 }} onClick={() => setConfirm({ forget: r })}>
                  Vergessen
                </button>
              </dd>
            </div>
          ))}
        </dl>
      </section>

      <section className="card">
        <h3>Über die App</h3>
        <p className="hint" style={{ margin: 0, fontSize: 14, lineHeight: 1.55 }}>
          Robot Tasks ist die Begleit-App für den Schreibtischroboter Robot Eyes. Auf dem iPhone braucht Bluetooth den
          Browser Bluefy (Safari hat kein Web Bluetooth). Füge die Seite zum Home-Bildschirm hinzu, dann öffnet sie sich
          wie eine App und funktioniert auch offline.
        </p>
      </section>

      {confirm === 'completed' && (
        <ConfirmDialog
          title="Erledigte Aufgaben löschen?"
          message={`${props.completedCount} ${props.completedCount === 1 ? 'erledigte Aufgabe wird' : 'erledigte Aufgaben werden'} von diesem iPhone und vom Roboter entfernt.`}
          confirmLabel="Löschen"
          onCancel={() => setConfirm(null)}
          onConfirm={async () => {
            setConfirm(null);
            const n = await repo.removeCompleted();
            props.onToast(`${n} ${n === 1 ? 'Aufgabe' : 'Aufgaben'} gelöscht.`);
          }}
        />
      )}
      {confirm && typeof confirm === 'object' && (
        <ConfirmDialog
          title="Diesen Roboter vergessen?"
          message="Sein Synchronisierungsstand wird entfernt. Bei der nächsten Verbindung wird die ganze Liste neu gesendet. Aufgaben werden nicht gelöscht."
          confirmLabel="Vergessen"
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
