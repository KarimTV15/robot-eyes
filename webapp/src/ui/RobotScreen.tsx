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
          <h1>Robot</h1>
          <div className="sub">Bluetooth sync with your Robot Eyes</div>
        </div>
      </header>

      <section className="card robot-hero" aria-live="polite">
        <div className="robot-face" data-on={on} aria-hidden="true">
          <span />
          <span />
        </div>
        <h2 data-testid="robot-headline">
          {head.title}
          {s.session?.kind === 'simulator' && <span className="sim-badge">Simulator</span>}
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
          Pairing: enter the 6-digit code shown on the robot's display in the dialog on your phone.
        </div>
      )}
      {s.notice && <div className="notice">{s.notice}</div>}
      {s.robotStatus?.storageError && (
        <div className="notice error">The robot reported a storage error. It keeps showing its last saved list.</div>
      )}

      {ble && !ble.ok && !attached && (
        <div className="notice info">
          <div>
            <strong>Bluetooth is not available in {bi.name}.</strong> {ble.detail}
            {bi.isIos && !bi.isBluefy && (
              <ol className="steps">
                <li>Install the free “Bluefy – Web BLE Browser” app from the App Store.</li>
                <li>Open this page’s address in Bluefy.</li>
                <li>Tap “Connect robot” and allow Bluetooth.</li>
              </ol>
            )}
          </div>
        </div>
      )}

      <div style={{ marginBottom: 18 }}>
        {!attached && ble?.ok && (
          <button className="btn" disabled={busy || s.phase === 'connecting'} onClick={() => run(() => manager.connect('ble'))}>
            {c.device?.kind === 'ble' && c.needsGesture ? 'Reconnect robot' : c.device?.kind === 'ble' ? 'Connect again' : 'Connect robot'}
          </button>
        )}
        {attached && (
          <>
            <button className="btn secondary" disabled={busy || s.phase === 'syncing'} onClick={() => props.engine.requestSync('manual', 0)}>
              Sync now
            </button>
            <button className="btn danger" disabled={busy} onClick={() => run(() => manager.disconnect())}>
              Disconnect
            </button>
          </>
        )}
      </div>

      <section className="card">
        <h3>Details</h3>
        <dl className="rows">
          <div>
            <dt>Robot</dt>
            <dd>{s.robot?.name ?? c.device?.name ?? '—'}</dd>
          </div>
          <div>
            <dt>Connection</dt>
            <dd>{s.session ? (s.session.kind === 'simulator' ? 'Desktop simulator (not Bluetooth)' : 'Bluetooth LE') : 'Not connected'}</dd>
          </div>
          <div>
            <dt>Last successful sync</dt>
            <dd data-testid="last-sync">{relativeTime(s.lastSyncAt, now)}</dd>
          </div>
          {s.robotStatus && (
            <div>
              <dt>Robot list revision</dt>
              <dd>
                {s.robotStatus.revision}
                {s.robotStatus.pending > 0 ? ` · ${s.robotStatus.pending} change(s) to fetch` : ''}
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
                <dt>Robot ID</dt>
                <dd className="mono">{s.robot.storeId}</dd>
              </div>
            </>
          )}
          {s.lastError && s.phase !== 'synced' && (
            <div>
              <dt>Last problem</dt>
              <dd>{s.lastError}</dd>
            </div>
          )}
        </dl>
      </section>

      <section className="card">
        <h3>How sync works</h3>
        <p className="hint" style={{ margin: 0, fontSize: 14, lineHeight: 1.5 }}>
          While this app is open and the robot is in range, every change is sent automatically and confirmed by the robot.
          iOS pauses the page in the background, so syncing continues when you open the app again. If the connection
          drops, the robot keeps showing its last confirmed list and nothing is lost here.
        </p>
      </section>

      <details className="card advanced">
        <summary>Developer: desktop simulator</summary>
        <p className="hint" style={{ fontSize: 13, lineHeight: 1.5 }}>
          Connects to the Robot Eyes emulator on a computer (RobotEyesEmulator.exe). This uses a local WebSocket, not
          Bluetooth, and is clearly marked as “Simulator”.
        </p>
        <div className="field">
          <label htmlFor="simurl">Simulator address</label>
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
          Connect to simulator
        </button>
      </details>
    </>
  );
}
