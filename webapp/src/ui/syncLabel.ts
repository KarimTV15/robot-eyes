import type { SyncStatus } from '../sync/engine';
import { formatDateTime } from '../model/task';
import type { ConnectionState } from '../sync/connection';

export type Tone = 'ok' | 'busy' | 'warn' | 'error' | 'idle';

export function relativeTime(ts: number | null, now = Date.now()): string {
  if (!ts) return 'noch nie';
  const s = Math.max(0, Math.round((now - ts) / 1000));
  if (s < 10) return 'gerade eben';
  if (s < 60) return `vor ${s} Sek.`;
  const m = Math.round(s / 60);
  if (m < 60) return `vor ${m} Min.`;
  const h = Math.round(m / 60);
  if (h < 24) return `vor ${h} Std.`;
  return `am ${formatDateTime(ts)}`;
}

/** Short status for the header pill. "Synced" only after the robot's ack. */
export function syncLabel(s: SyncStatus, c: ConnectionState): { text: string; tone: Tone } {
  const unsupported = c.availability.ble && !c.availability.ble.ok && c.device?.kind !== 'simulator' && !s.session;
  switch (s.phase) {
    case 'syncing':
      return { text: 'Synchronisiere …', tone: 'busy' };
    case 'synced':
      return { text: 'Synchronisiert', tone: 'ok' };
    case 'connected':
      return { text: 'Verbunden', tone: 'busy' };
    case 'connecting':
      return { text: 'Verbinde …', tone: 'busy' };
    case 'error':
      return { text: 'Sync-Fehler', tone: 'error' };
    default:
      if (c.reconnecting) return { text: 'Verbinde erneut …', tone: 'warn' };
      if (unsupported) return { text: 'Kein Bluetooth', tone: 'idle' };
      if (!c.device) return { text: 'Kein Roboter', tone: 'idle' };
      return { text: 'Nicht verbunden', tone: 'warn' };
  }
}

export function phaseHeadline(s: SyncStatus, c: ConnectionState): { title: string; text: string } {
  const name = s.session?.name ?? c.device?.name ?? 'Roboter';
  switch (s.phase) {
    case 'connecting':
      return { title: 'Verbinde …', text: `Suche ${name}.` };
    case 'connected':
      return { title: 'Verbunden', text: 'Erste Synchronisierung wird vorbereitet …' };
    case 'syncing':
      return { title: 'Synchronisiere …', text: 'Deine Aufgaben werden an den Roboter gesendet. Du kannst die App weiter benutzen.' };
    case 'synced':
      return { title: `${name} ist aktuell`, text: 'Änderungen werden automatisch gesendet, solange die App geöffnet ist.' };
    case 'error':
      return { title: 'Sync-Fehler', text: s.lastError ?? 'Etwas ist schiefgelaufen. Deine Aufgaben sind auf diesem iPhone sicher.' };
    default:
      if (c.reconnecting) return { title: 'Verbinde erneut …', text: `${name} ist außer Reichweite. Neuer Versuch läuft.` };
      if (c.device) return { title: 'Nicht verbunden', text: s.lastError ? `${s.lastError.replace(/[.!]+$/, '')}. Deine Aufgaben sind auf diesem iPhone sicher.` : 'Deine Aufgaben sind auf diesem iPhone sicher.' };
      return { title: 'Noch kein Roboter', text: 'Verbinde deine Robot Eyes, um deine Aufgaben auf dem runden Display zu sehen.' };
  }
}
