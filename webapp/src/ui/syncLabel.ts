import type { SyncStatus } from '../sync/engine';
import { formatDateTime } from '../model/task';
import type { ConnectionState } from '../sync/connection';
import { LOST_SHOW_MS } from '../sync/connection';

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

/** The six connection states (same words as on the robot display). */
export const CONNECTION_TEXT = {
  notConnected: 'Nicht verbunden',
  connecting: 'Verbindung wird hergestellt',
  connected: 'Verbunden',
  syncing: 'Synchronisierung',
  lost: 'Verbindung verloren',
  retrying: 'Erneuter Verbindungsversuch',
} as const;

/** True while "Verbindung verloren" is shown after an unexpected drop. */
export function justLost(s: SyncStatus, c: ConnectionState, now = Date.now()): boolean {
  return !s.session && c.lostAt !== null && now - c.lostAt < LOST_SHOW_MS;
}

/** Short status for the header pill. "Synced" only after the robot's ack. */
export function syncLabel(s: SyncStatus, c: ConnectionState, now = Date.now()): { text: string; tone: Tone } {
  const unsupported = c.availability.ble && !c.availability.ble.ok && c.device?.kind !== 'simulator' && !s.session;
  if (justLost(s, c, now)) return { text: CONNECTION_TEXT.lost, tone: 'error' };
  switch (s.phase) {
    case 'syncing':
      return { text: CONNECTION_TEXT.syncing, tone: 'busy' };
    case 'synced':
      return { text: 'Synchronisiert', tone: 'ok' };
    case 'connected':
      return { text: CONNECTION_TEXT.connected, tone: 'busy' };
    case 'connecting':
      return c.reconnecting ? { text: CONNECTION_TEXT.retrying, tone: 'warn' } : { text: CONNECTION_TEXT.connecting, tone: 'busy' };
    case 'error':
      // A failed reconnect attempt is not an error yet: the next one is planned.
      if (!s.session && c.reconnecting) return { text: CONNECTION_TEXT.retrying, tone: 'warn' };
      return { text: 'Sync-Fehler', tone: 'error' };
    default:
      if (c.reconnecting) return { text: CONNECTION_TEXT.retrying, tone: 'warn' };
      if (unsupported) return { text: 'Kein Bluetooth', tone: 'idle' };
      if (!c.device) return { text: 'Kein Roboter', tone: 'idle' };
      return { text: CONNECTION_TEXT.notConnected, tone: 'warn' };
  }
}

export function phaseHeadline(s: SyncStatus, c: ConnectionState, now = Date.now()): { title: string; text: string } {
  const name = s.session?.name ?? c.device?.name ?? 'Roboter';
  if (justLost(s, c, now))
    return { title: CONNECTION_TEXT.lost, text: `${name} ist nicht mehr erreichbar. Gleich folgt ein neuer Versuch – deine Aufgaben sind auf diesem iPhone sicher.` };
  switch (s.phase) {
    case 'connecting':
      return c.reconnecting
        ? { title: CONNECTION_TEXT.retrying, text: `Suche ${name} erneut.` }
        : { title: CONNECTION_TEXT.connecting, text: `Suche ${name}.` };
    case 'connected':
      return { title: CONNECTION_TEXT.connected, text: 'Erste Synchronisierung wird vorbereitet …' };
    case 'syncing':
      return { title: CONNECTION_TEXT.syncing, text: 'Deine Aufgaben werden an den Roboter gesendet. Du kannst die App weiter benutzen.' };
    case 'synced':
      return { title: `${name} ist aktuell`, text: 'Änderungen werden automatisch gesendet, solange die App geöffnet ist.' };
    case 'error':
      if (!s.session && c.reconnecting)
        return { title: CONNECTION_TEXT.retrying, text: `${name} ist gerade nicht erreichbar. Neuer Versuch läuft – deine Aufgaben sind auf diesem iPhone sicher.` };
      return { title: 'Sync-Fehler', text: s.lastError ?? 'Etwas ist schiefgelaufen. Deine Aufgaben sind auf diesem iPhone sicher.' };
    default:
      if (c.reconnecting) return { title: CONNECTION_TEXT.retrying, text: `${name} ist außer Reichweite. Neuer Versuch läuft.` };
      if (c.device) return { title: CONNECTION_TEXT.notConnected, text: s.lastError ? `${s.lastError.replace(/[.!]+$/, '')}. Deine Aufgaben sind auf diesem iPhone sicher.` : 'Deine Aufgaben sind auf diesem iPhone sicher.' };
      return { title: 'Noch kein Roboter', text: 'Verbinde deine Robot Eyes, um deine Aufgaben auf dem runden Display zu sehen.' };
  }
}
