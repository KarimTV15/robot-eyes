import type { SyncStatus } from '../sync/engine';
import type { ConnectionState } from '../sync/connection';

export type Tone = 'ok' | 'busy' | 'warn' | 'error' | 'idle';

export function relativeTime(ts: number | null, now = Date.now()): string {
  if (!ts) return 'never';
  const s = Math.max(0, Math.round((now - ts) / 1000));
  if (s < 10) return 'just now';
  if (s < 60) return `${s} s ago`;
  const m = Math.round(s / 60);
  if (m < 60) return `${m} min ago`;
  const h = Math.round(m / 60);
  if (h < 24) return `${h} h ago`;
  return new Date(ts).toLocaleDateString(undefined, { day: 'numeric', month: 'short', hour: '2-digit', minute: '2-digit' });
}

/** Short status for the header pill. "Synced" only after the robot's ack. */
export function syncLabel(s: SyncStatus, c: ConnectionState): { text: string; tone: Tone } {
  const unsupported = c.availability.ble && !c.availability.ble.ok && c.device?.kind !== 'simulator' && !s.session;
  switch (s.phase) {
    case 'syncing':
      return { text: 'Syncing…', tone: 'busy' };
    case 'synced':
      return { text: 'Synced', tone: 'ok' };
    case 'connected':
      return { text: 'Connected', tone: 'busy' };
    case 'connecting':
      return { text: 'Connecting…', tone: 'busy' };
    case 'error':
      return { text: 'Sync problem', tone: 'error' };
    default:
      if (c.reconnecting) return { text: 'Reconnecting…', tone: 'warn' };
      if (unsupported) return { text: 'No Bluetooth', tone: 'idle' };
      if (!c.device) return { text: 'No robot', tone: 'idle' };
      return { text: 'Offline', tone: 'warn' };
  }
}

export function phaseHeadline(s: SyncStatus, c: ConnectionState): { title: string; text: string } {
  const name = s.session?.name ?? c.device?.name ?? 'Robot';
  switch (s.phase) {
    case 'connecting':
      return { title: 'Connecting…', text: `Looking for ${name}.` };
    case 'connected':
      return { title: 'Connected', text: 'Preparing the first sync…' };
    case 'syncing':
      return { title: 'Syncing', text: 'Sending your tasks to the robot. You can keep using the app.' };
    case 'synced':
      return { title: `${name} is up to date`, text: 'Changes are sent automatically while this app is open.' };
    case 'error':
      return { title: 'Sync problem', text: s.lastError ?? 'Something went wrong. Your tasks are safe on this phone.' };
    default:
      if (c.reconnecting) return { title: 'Reconnecting…', text: `${name} is out of reach. Trying again.` };
      if (c.device) return { title: 'Not connected', text: s.lastError ? `${s.lastError}. Your tasks are safe on this phone.` : 'Your tasks are safe on this phone.' };
      return { title: 'No robot yet', text: 'Connect your Robot Eyes to show your tasks on its round display.' };
  }
}
