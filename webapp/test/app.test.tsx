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
  await screen.findByRole('heading', { name: 'My Tasks' });
  return { repo, factory };
}

afterEach(() => {
  cleanup();
  for (const r of repos) r.close();
  repos = [];
  localStorage.clear();
});

async function addTask(title: string, priority?: 'Low' | 'Normal' | 'High') {
  fireEvent.click(screen.getByRole('button', { name: 'Add task' }));
  const dialog = await screen.findByRole('dialog', { name: 'New task' });
  fireEvent.change(within(dialog).getByPlaceholderText('What needs to be done?'), { target: { value: title } });
  if (priority) fireEvent.click(within(dialog).getByRole('button', { name: priority }));
  fireEvent.click(within(dialog).getByRole('button', { name: 'Add task' }));
  await waitFor(() => expect(screen.queryByRole('dialog')).toBeNull());
}

describe('App', () => {
  it('shows an empty state, then creates a task with priority', async () => {
    const { repo } = await mount();
    expect(screen.getByRole('heading', { level: 2 }).textContent).toBe('All clear');
    await addTask('Test the robot', 'High');
    const list = await screen.findByRole('list', { name: 'Active tasks' });
    expect(within(list).getByText('Test the robot')).toBeTruthy();
    const [t] = await repo.all();
    expect(t).toMatchObject({ title: 'Test the robot', priority: 'high', completed: false });
  });

  it('completes, reopens, edits and deletes (with confirmation and undo)', async () => {
    const { repo } = await mount();
    await addTask('Water the plants');
    fireEvent.click(await screen.findByRole('checkbox', { name: 'Complete "Water the plants"' }));
    const done = await screen.findByRole('list', { name: 'Completed tasks' });
    expect(within(done).getByText('Water the plants')).toBeTruthy();
    fireEvent.click(within(done).getByRole('checkbox', { name: 'Reopen "Water the plants"' }));
    await waitFor(() => expect(screen.queryByRole('list', { name: 'Completed tasks' })).toBeNull());

    fireEvent.click(screen.getByRole('button', { name: 'Edit "Water the plants"' }));
    const dialog = await screen.findByRole('dialog', { name: 'Edit task' });
    fireEvent.change(within(dialog).getByDisplayValue('Water the plants'), { target: { value: 'Water the plants 🌱' } });
    fireEvent.click(within(dialog).getByRole('button', { name: 'Save changes' }));
    await screen.findByText('Water the plants 🌱');

    fireEvent.click(screen.getByRole('button', { name: 'Edit "Water the plants 🌱"' }));
    fireEvent.click(await screen.findByRole('button', { name: 'Delete task' }));
    const confirm = await screen.findByRole('alertdialog');
    fireEvent.click(within(confirm).getByRole('button', { name: 'Delete' }));
    await waitFor(() => expect(screen.queryByText('Water the plants 🌱')).toBeNull());
    expect((await repo.all())[0].deletedAt).not.toBeNull(); // tombstone, not erased

    fireEvent.click(await screen.findByRole('button', { name: 'Undo' }));
    await screen.findByText('Water the plants 🌱');
  });

  it('searches (umlaut-insensitive) and filters', async () => {
    const { repo } = await mount();
    await addTask('Müll rausbringen');
    await addTask('Steuer machen');
    fireEvent.change(screen.getByRole('searchbox', { name: 'Search tasks' }), { target: { value: 'mull' } });
    await waitFor(() => expect(screen.queryByText('Steuer machen')).toBeNull());
    expect(screen.getByText('Müll rausbringen')).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: 'Clear search' }));
    await screen.findByText('Steuer machen');
    fireEvent.click(screen.getByRole('checkbox', { name: 'Complete "Steuer machen"' }));
    // Completing is async (IndexedDB): wait until it is stored before filtering.
    await waitFor(async () => expect((await repo.all()).find((x) => x.title === 'Steuer machen')?.completed).toBe(true));
    const filter = screen.getByRole('group', { name: 'Filter' });
    fireEvent.click(within(filter).getByRole('button', { name: /done|completed/i }));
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
    fireEvent.click(within(screen.getByRole('navigation', { name: 'Main' })).getByRole('button', { name: 'Robot' }));
    expect(await screen.findByText((_, el) => el?.tagName === 'STRONG' && /Bluetooth is not available/.test(el.textContent ?? ''))).toBeTruthy();
    expect(screen.queryByRole('button', { name: 'Connect robot' })).toBeNull();
  });
});
