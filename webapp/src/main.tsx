import { StrictMode } from 'react';
import { createRoot } from 'react-dom/client';
import { App } from './App';
import { TaskRepository } from './db/repository';
import { SyncEngine } from './sync/engine';
import { ConnectionManager } from './sync/connection';
import { WebBluetoothConnector } from './ble/webBluetooth';
import { DEFAULT_SIMULATOR_URL, SimulatorConnector } from './ble/simulator';
import './styles.css';

async function start() {
  const root = createRoot(document.getElementById('root')!);
  let repo: TaskRepository;
  try {
    repo = await TaskRepository.open();
  } catch (e) {
    root.render(
      <div className="app">
        <div className="notice error">
          Dein Browser blockiert den lokalen Speicher ({(e as Error).message}). Das kann im privaten Modus passieren – öffne die App in einem normalen Fenster.
        </div>
      </div>,
    );
    return;
  }
  const engine = new SyncEngine(repo);
  const manager = new ConnectionManager(
    repo,
    engine,
    { ble: new WebBluetoothConnector(), simulator: new SimulatorConnector(DEFAULT_SIMULATOR_URL) },
    DEFAULT_SIMULATOR_URL,
  );
  root.render(
    <StrictMode>
      <App repo={repo} engine={engine} manager={manager} />
    </StrictMode>,
  );
  void manager.resume();
  // Dev aid / demo hooks (no data leaves the device).
  (window as unknown as Record<string, unknown>).robotTasks = { repo, engine, manager };

  if ('serviceWorker' in navigator && import.meta.env.PROD) {
    navigator.serviceWorker.register('./sw.js').catch(() => undefined);
  }
}

void start();
