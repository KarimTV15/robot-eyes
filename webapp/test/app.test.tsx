// UI tests: the real App against a fake IndexedDB. jsdom has no Web Bluetooth,
// which also covers the "browser without Bluetooth" path (e.g. iOS Safari).
import { afterEach, describe, expect, it } from 'vitest';
import { act, cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { IDBFactory } from 'fake-indexeddb';
import { App } from '../src/App';
import { TaskRepository } from '../src/db/repository';
import { SyncEngine } from '../src/sync/engine';
import { ConnectionManager } from '../src/sync/connection';
import { WebBluetoothConnector } from '../src/ble/webBluetooth';
import { SimulatorConnector } from '../src/ble/simulator';

let repos: TaskRepository[] = [];

async function mount(factory = new IDBFactory()) {
  const repo = await TaskRepository.open({ factory, name: 'ui' });
  repos.push(repo);
  const engine = new SyncEngine(repo);
  const url = 'ws://127.0.0.1:1';
  const manager = new ConnectionManager(repo, engine, { ble: new WebBluetoothConnector(), simulator: new SimulatorConnector(url) }, url);
  render(<App repo={repo} engine={engine} manager={manager} />);
  await act(async () => {
    await manager.resume(); // as main.tsx does on start
  });
  await screen.findByRole('heading', { name: 'Meine Aufgaben' });
  return { repo, factory };
}

afterEach(() => {
  cleanup();
  for (const r of repos) r.close();
  repos = [];
  localStorage.clear();
});

async function addTask(title: string, priority?: 'Niedrig' | 'Normal' | 'Hoch') {
  fireEvent.click(screen.getByRole('button', { name: 'Aufgabe hinzufügen' }));
  const dialog = await screen.findByRole('dialog', { name: 'Neue Aufgabe' });
  fireEvent.change(within(dialog).getByPlaceholderText('Was ist zu tun?'), { target: { value: title } });
  if (priority) fireEvent.click(within(dialog).getByRole('button', { name: priority }));
  fireEvent.click(within(dialog).getByRole('button', { name: 'Aufgabe hinzufügen' }));
  await waitFor(() => expect(screen.queryByRole('dialog')).toBeNull());
}

describe('App', () => {
  it('shows an empty state, then creates a task with priority', async () => {
    const { repo } = await mount();
    expect(screen.getByRole('heading', { level: 2 }).textContent).toBe('Keine Aufgaben vorhanden');
    await addTask('Test the robot', 'Hoch');
    const list = await screen.findByRole('list', { name: 'Offene Aufgaben' });
    expect(within(list).getByText('Test the robot')).toBeTruthy();
    const [t] = await repo.all();
    expect(t).toMatchObject({ title: 'Test the robot', priority: 'high', completed: false });
  });

  it('completes, reopens, edits and deletes (with confirmation and undo)', async () => {
    const { repo } = await mount();
    await addTask('Water the plants');
    fireEvent.click(await screen.findByRole('checkbox', { name: '„Water the plants“ als erledigt markieren' }));
    const done = await screen.findByRole('list', { name: 'Erledigte Aufgaben' });
    expect(within(done).getByText('Water the plants')).toBeTruthy();
    fireEvent.click(within(done).getByRole('checkbox', { name: '„Water the plants“ wieder öffnen' }));
    await waitFor(() => expect(screen.queryByRole('list', { name: 'Erledigte Aufgaben' })).toBeNull());

    fireEvent.click(screen.getByRole('button', { name: '„Water the plants“ bearbeiten' }));
    const dialog = await screen.findByRole('dialog', { name: 'Aufgabe bearbeiten' });
    fireEvent.change(within(dialog).getByDisplayValue('Water the plants'), { target: { value: 'Water the plants 🌱' } });
    fireEvent.click(within(dialog).getByRole('button', { name: 'Änderungen speichern' }));
    await screen.findByText('Water the plants 🌱');

    fireEvent.click(screen.getByRole('button', { name: '„Water the plants 🌱“ bearbeiten' }));
    fireEvent.click(await screen.findByRole('button', { name: 'Aufgabe löschen' }));
    const confirm = await screen.findByRole('alertdialog');
    fireEvent.click(within(confirm).getByRole('button', { name: 'Löschen' }));
    await waitFor(() => expect(screen.queryByText('Water the plants 🌱')).toBeNull());
    expect((await repo.all())[0].deletedAt).not.toBeNull(); // tombstone, not erased

    fireEvent.click(await screen.findByRole('button', { name: 'Rückgängig' }));
    await screen.findByText('Water the plants 🌱');
  });

  it('searches (umlaut-insensitive) and filters', async () => {
    const { repo } = await mount();
    await addTask('Müll rausbringen');
    await addTask('Steuer machen');
    fireEvent.change(screen.getByRole('searchbox', { name: 'Aufgaben durchsuchen' }), { target: { value: 'mull' } });
    await waitFor(() => expect(screen.queryByText('Steuer machen')).toBeNull());
    expect(screen.getByText('Müll rausbringen')).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: 'Suche löschen' }));
    await screen.findByText('Steuer machen');
    fireEvent.click(screen.getByRole('checkbox', { name: '„Steuer machen“ als erledigt markieren' }));
    // Completing is async (IndexedDB): wait until it is stored before filtering.
    await waitFor(async () => expect((await repo.all()).find((x) => x.title === 'Steuer machen')?.completed).toBe(true));
    const filter = screen.getByRole('group', { name: 'Filter' });
    fireEvent.click(within(filter).getByRole('button', { name: /erledigt/i }));
    await waitFor(() => expect(screen.queryByText('Müll rausbringen')).toBeNull());
    expect(await screen.findByText('Steuer machen')).toBeTruthy();
  });

  it('keeps tasks after a restart (new app instance, same database)', async () => {
    const { factory } = await mount();
    await addTask('Survives a reload');
    cleanup();
    for (const r of repos) r.close();
    repos = [];
    await mount(factory);
    expect(await screen.findByText('Survives a reload')).toBeTruthy();
  });

  it('explains missing Bluetooth instead of crashing', async () => {
    await mount();
    fireEvent.click(within(screen.getByRole('navigation', { name: 'Hauptnavigation' })).getByRole('button', { name: 'Roboter' }));
    expect(await screen.findByText((_, el) => el?.tagName === 'STRONG' && /Bluetooth ist in .* nicht verfügbar/.test(el.textContent ?? ''))).toBeTruthy();
    expect(screen.queryByRole('button', { name: 'Roboter verbinden' })).toBeNull();
  });

  it('shows German dates and labels (DD.MM.YYYY, Heute, Morgen, Überfällig)', async () => {
    const { repo } = await mount();
    const now = new Date();
    const key = (d: Date) => `${d.getFullYear()}-${String(d.getMonth() + 1).padStart(2, '0')}-${String(d.getDate()).padStart(2, '0')}`;
    const later = new Date(now.getFullYear() + 1, 2, 7);
    const past = new Date(now.getTime() - 3 * 86_400_000);
    await repo.create({ title: 'Heute fällig', description: '', priority: 'normal', dueDate: key(now) });
    await repo.create({ title: 'Später fällig', description: '', priority: 'low', dueDate: key(later) });
    await repo.create({ title: 'Schon vorbei', description: '', priority: 'high', dueDate: key(past) });
    expect(await screen.findByText('Heute')).toBeTruthy();
    expect(await screen.findByText(`07.03.${later.getFullYear()}`)).toBeTruthy();
    expect(await screen.findByText(/^Überfällig · /)).toBeTruthy();
    expect(screen.getByText('Hoch')).toBeTruthy();
    expect(screen.getByTestId('counts').textContent).toBe('3 offen · 0 erledigt');
  });
});
