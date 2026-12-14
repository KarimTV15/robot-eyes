import { useState } from 'react';
import type { SyncEngine, SyncStatus } from '../sync/engine';
import type { ConnectionManager, ConnectionState } from '../sync/connection';
import { browserInfo } from '../ble/webBluetooth';
import { phaseHeadline, relativeTime } from './syncLabel';
import { useTick } from './hooks';

export function RobotScreen(props: { sync: SyncStatus; conn: ConnectionState; manager: ConnectionManager; engine: SyncEngine }) {
  const { sync: s, conn: c, manager } = props;
  const now = useTick(10_000);
  const [busy, setBusy] = useState(false);
  const [simUrl, setSimUrl] = useState(c.simulatorUrl);
  const head = phaseHeadline(s, c);
  const attached = !!s.session;
  const ble = c.availability.ble;
  const bi = browserInfo();
  const on = s.phase === 'synced' || s.phase === 'syncing' || s.phase === 'connected';

  const run = async (fn: () => Promise<void>) => {
    setBusy(true);
    try {
      await fn();
    } catch {
      /* shown via engine status */
    } finally {
      setBusy(false);
    }
  };

  return (
    <>
      <header className="header">
        <div>
          <h1>Roboter</h1>
          <div className="sub">Bluetooth-Verbindung mit deinen Robot Eyes</div>
        </div>
      </header>

      <section className="card robot-hero" aria-live="polite">
        <div className="robot-face" data-on={on} aria-hidden="true">
          <span />
          <span />
        </div>
        <h2 data-testid="robot-headline">
          {head.title}
          {s.session?.kind === 'simulator' && <span className="sim-badge">Simulation</span>}
        </h2>
        <p>{head.text}</p>
        {s.progress && s.progress.total > 1 && (
          <div className="progress" role="progressbar" aria-valuemin={0} aria-valuemax={s.progress.total} aria-valuenow={s.progress.sent}>
            <div style={{ width: `${(100 * s.progress.sent) / s.progress.total}%` }} />
          </div>
        )}
      </section>

      {s.robotStatus?.pairing && (
        <div className="notice info" role="alert">
          Koppeln: Gib den 6-stelligen Code vom Roboter-Display im Dialog auf deinem iPhone ein.
        </div>
      )}
      {s.notice && <div className="notice">{s.notice}</div>}
      {s.robotStatus?.storageError && (
        <div className="notice error">Der Roboter meldet einen Speicherfehler. Er zeigt weiter seine zuletzt gespeicherte Liste.</div>
      )}

      {ble && !ble.ok && !attached && (
        <div className="notice info">
          <div>
            <strong>Bluetooth ist in {bi.name} nicht verfügbar.</strong> {ble.detail}
            {bi.isIos && !bi.isBluefy && (
              <ol className="steps">
                <li>Installiere die kostenlose App „Bluefy – Web BLE Browser“ aus dem App Store.</li>
                <li>Öffne die Adresse dieser Seite in Bluefy.</li>
                <li>Tippe auf „Roboter verbinden“ und erlaube Bluetooth.</li>
              </ol>
            )}
          </div>
        </div>
      )}

      <div style={{ marginBottom: 18 }}>
        {!attached && ble?.ok && (
          <button className="btn" disabled={busy || s.phase === 'connecting'} onClick={() => run(() => manager.connect('ble'))}>
            {c.device?.kind === 'ble' && c.needsGesture ? 'Roboter erneut verbinden' : c.device?.kind === 'ble' ? 'Erneut verbinden' : 'Roboter verbinden'}
          </button>
        )}
        {attached && (
          <>
            <button className="btn secondary" disabled={busy || s.phase === 'syncing'} onClick={() => props.engine.requestSync('manual', 0)}>
              Jetzt synchronisieren
            </button>
            <button className="btn danger" disabled={busy} onClick={() => run(() => manager.disconnect())}>
              Trennen
            </button>
          </>
        )}
      </div>

      <section className="card">
        <h3>Gerätestatus</h3>
        <dl className="rows">
          <div>
            <dt>Roboter</dt>
            <dd>{s.robot?.name ?? c.device?.name ?? '—'}</dd>
          </div>
          <div>
            <dt>Verbindung</dt>
            <dd>{s.session ? (s.session.kind === 'simulator' ? 'Desktop-Simulation (kein Bluetooth)' : 'Bluetooth LE · Verbunden') : 'Nicht verbunden'}</dd>
          </div>
          <div>
            <dt>Zuletzt synchronisiert</dt>
            <dd data-testid="last-sync">{relativeTime(s.lastSyncAt, now)}</dd>
          </div>
          {s.robotStatus && (
            <div>
              <dt>Listenstand auf dem Roboter</dt>
              <dd>
                {s.robotStatus.revision}
                {s.robotStatus.pending > 0 ? ` · ${s.robotStatus.pending} ${s.robotStatus.pending === 1 ? 'Änderung' : 'Änderungen'} abzuholen` : ''}
              </dd>
            </div>
          )}
          {s.robot && (
            <>
              <div>
                <dt>Firmware</dt>
                <dd>{s.robot.firmware}</dd>
              </div>
              <div>
                <dt>Roboter-ID</dt>
                <dd className="mono">{s.robot.storeId}</dd>
              </div>
            </>
          )}
          {s.lastError && s.phase !== 'synced' && (
            <div>
              <dt>Letztes Problem</dt>
              <dd>{s.lastError}</dd>
            </div>
          )}
        </dl>
      </section>

      <section className="card">
        <h3>So funktioniert die Synchronisierung</h3>
        <p className="hint" style={{ margin: 0, fontSize: 14, lineHeight: 1.5 }}>
          Solange diese App geöffnet ist und der Roboter in Reichweite ist, wird jede Änderung automatisch gesendet und
          vom Roboter bestätigt. iOS pausiert die Seite im Hintergrund – die Synchronisierung geht weiter, sobald du die
          App wieder öffnest. Bricht die Verbindung ab, zeigt der Roboter seine zuletzt bestätigte Liste, und hier geht
          nichts verloren.
        </p>
      </section>

      <section className="card">
        <h3>Musik</h3>
        <p className="hint" style={{ margin: 0, fontSize: 14, lineHeight: 1.5 }}>
          Titel, Interpret und Wiedergabestatus holt sich der Roboter direkt vom iPhone (Apple Media Service), solange er
          mit dieser App verbunden ist. Auf dem Roboter steuerst du Wiedergabe/Pause, vor und zurück. Diese Web-App selbst
          kann die Musik anderer Apps nicht lesen, und Albumcover überträgt iOS dabei nicht. Am echten iPhone ist das
          noch nicht getestet.
        </p>
      </section>

      <details className="card advanced">
        <summary>Entwickler: Desktop-Simulation</summary>
        <p className="hint" style={{ fontSize: 13, lineHeight: 1.5 }}>
          Verbindet mit dem Robot-Eyes-Emulator auf einem Computer (RobotEyesEmulator.exe). Das läuft über einen lokalen
          WebSocket, nicht über Bluetooth, und ist deutlich als „Simulation“ gekennzeichnet.
        </p>
        <div className="field">
          <label htmlFor="simurl">Adresse der Simulation</label>
          <input id="simurl" className="input mono" value={simUrl} onChange={(e) => setSimUrl(e.target.value)} spellCheck={false} />
        </div>
        <button
          className="btn secondary"
          disabled={busy || attached}
          onClick={() =>
            run(async () => {
              manager.setSimulatorUrl(simUrl.trim());
              await manager.connect('simulator');
            })
          }
        >
          Mit Simulation verbinden
        </button>
      </details>
    </>
  );
}
