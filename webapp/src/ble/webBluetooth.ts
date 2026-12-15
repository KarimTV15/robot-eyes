// Real Bluetooth LE via the Web Bluetooth API (Bluefy on iPhone, Chrome/Edge on
// desktop and Android). Standard iOS Safari has no Web Bluetooth.
/// <reference types="web-bluetooth" />
import { DEVICE_NAME, UUIDS } from '../protocol/generated';
import { TransportError, type Availability, type Connector, type RobotSession } from './types';

/** Full robot name (scan response). Browsers merge the scan response into
 *  what they filter on; unrelated devices named just "Robot…" do not match. */
const ROBOT_NAME_PREFIX = DEVICE_NAME;

/** Serializes GATT operations: most implementations allow only one at a time. */
class GattQueue {
  private tail: Promise<unknown> = Promise.resolve();
  run<T>(op: () => Promise<T>): Promise<T> {
    const next = this.tail.then(op, op);
    this.tail = next.catch(() => undefined);
    return next;
  }
}

function mapError(e: unknown, what: string): TransportError {
  if (e instanceof TransportError) return e;
  const err = e as DOMException;
  const msg = err?.message || String(e);
  switch (err?.name) {
    case 'NotFoundError':
      return /cancel/i.test(msg)
        ? new TransportError('Kein Roboter ausgewählt.', 'cancelled')
        : new TransportError(`${what}: Roboter nicht gefunden (${msg})`, 'not-found');
    case 'SecurityError':
    case 'NotAllowedError':
      return new TransportError(`${what}: Bluetooth-Berechtigung oder Kopplung abgelehnt (${msg})`, 'security');
    case 'NetworkError':
      return new TransportError(`${what}: Verbindung zum Roboter getrennt (${msg})`, 'disconnected');
    case 'NotSupportedError':
      return new TransportError(`${what}: von diesem Browser nicht unterstützt (${msg})`, 'unsupported');
    default:
      return new TransportError(`${what}: ${msg}`, 'gatt');
  }
}

const sessionsByDevice = new Map<string, BluetoothDevice>();

class WebBluetoothSession implements RobotSession {
  readonly kind = 'ble' as const;
  readonly maxWrite = null; // Web Bluetooth does not expose the ATT MTU
  private queue = new GattQueue();
  private cbs: (() => void)[] = [];
  private open = true;

  constructor(
    private device: BluetoothDevice,
    private chars: Record<'info' | 'command' | 'data' | 'ack' | 'status', BluetoothRemoteGATTCharacteristic>,
  ) {
    device.addEventListener('gattserverdisconnected', this.handleDisconnect);
  }

  get name(): string {
    return this.device.name || DEVICE_NAME;
  }
  get deviceId(): string {
    return this.device.id;
  }
  get connected(): boolean {
    return this.open && !!this.device.gatt?.connected;
  }

  private handleDisconnect = () => {
    if (!this.open) return;
    this.open = false;
    this.device.removeEventListener('gattserverdisconnected', this.handleDisconnect);
    for (const cb of this.cbs) cb();
  };

  private async readValue(c: BluetoothRemoteGATTCharacteristic, what: string): Promise<Uint8Array> {
    try {
      const v = await this.queue.run(() => c.readValue());
      return new Uint8Array(v.buffer.slice(v.byteOffset, v.byteOffset + v.byteLength));
    } catch (e) {
      throw mapError(e, what);
    }
  }

  readInfo(): Promise<Uint8Array> {
    return this.readValue(this.chars.info, 'Roboterinfo lesen');
  }
  readStatus(): Promise<Uint8Array> {
    return this.readValue(this.chars.status, 'Roboterstatus lesen');
  }

  async write(channel: 'command' | 'data', frame: Uint8Array): Promise<void> {
    const c = this.chars[channel];
    try {
      await this.queue.run(() =>
        typeof c.writeValueWithResponse === 'function' ? c.writeValueWithResponse(new Uint8Array(frame)) : c.writeValue(new Uint8Array(frame)),
      );
    } catch (e) {
      throw mapError(e, 'An den Roboter senden');
    }
  }

  async subscribe(onAck: (frame: Uint8Array) => void, onStatus: (value: Uint8Array) => void): Promise<void> {
    const listen = (c: BluetoothRemoteGATTCharacteristic, fn: (v: Uint8Array) => void) => {
      c.addEventListener('characteristicvaluechanged', (ev) => {
        const v = (ev.target as BluetoothRemoteGATTCharacteristic).value;
        if (v) fn(new Uint8Array(v.buffer.slice(v.byteOffset, v.byteOffset + v.byteLength)));
      });
    };
    listen(this.chars.ack, onAck);
    listen(this.chars.status, onStatus);
    try {
      // The first access to an encrypted characteristic triggers OS pairing.
      await this.queue.run(() => this.chars.ack.startNotifications());
      await this.queue.run(() => this.chars.status.startNotifications());
    } catch (e) {
      throw mapError(e, 'Benachrichtigungen abonnieren');
    }
  }

  onDisconnect(cb: () => void): void {
    this.cbs.push(cb);
  }

  async disconnect(): Promise<void> {
    this.device.gatt?.disconnect();
    this.handleDisconnect();
  }
}

async function openSession(device: BluetoothDevice): Promise<RobotSession> {
  if (!device.gatt) throw new TransportError('Dieses Gerät hat keinen GATT-Server.', 'gatt');
  try {
    const server = await device.gatt.connect();
    const service = await server.getPrimaryService(UUIDS.service);
    const get = (u: string) => service.getCharacteristic(u);
    const [info, command, data, ack, status] = await Promise.all([
      get(UUIDS.info),
      get(UUIDS.command),
      get(UUIDS.data),
      get(UUIDS.ack),
      get(UUIDS.status),
    ]);
    sessionsByDevice.set(device.id, device);
    return new WebBluetoothSession(device, { info, command, data, ack, status });
  } catch (e) {
    try {
      device.gatt.disconnect();
    } catch {
      /* ignore */
    }
    throw mapError(e, 'Mit dem Roboter verbinden');
  }
}

export class WebBluetoothConnector implements Connector {
  readonly kind = 'ble' as const;
  readonly label = 'Bluetooth';

  async availability(): Promise<Availability> {
    if (typeof window !== 'undefined' && !window.isSecureContext)
      return { ok: false, reason: 'insecure-context', detail: 'Bluetooth braucht eine sichere Seite (https://).' };
    const bt = typeof navigator !== 'undefined' ? navigator.bluetooth : undefined;
    if (!bt || typeof bt.requestDevice !== 'function')
      return {
        ok: false,
        reason: 'no-api',
        detail: 'Dieser Browser hat kein Web Bluetooth. Öffne die Seite auf dem iPhone im Browser Bluefy.',
      };
    if (typeof bt.getAvailability === 'function') {
      try {
        if (!(await bt.getAvailability()))
          return { ok: false, reason: 'no-adapter', detail: 'Bluetooth ist ausgeschaltet oder nicht verfügbar.' };
      } catch {
        /* some browsers throw: assume available */
      }
    }
    return { ok: true };
  }

  async pickAndConnect(): Promise<RobotSession> {
    let device: BluetoothDevice;
    try {
      // Only robots are offered - never arbitrary devices. Firmware 0.5 puts
      // the service UUID into the scan response (the advertisement carries
      // the AMS solicitation for iOS Settings), so the robot's name is a
      // second filter; openSession() then requires our service and refuses
      // anything else.
      device = await navigator.bluetooth.requestDevice({
        filters: [{ services: [UUIDS.service] }, { namePrefix: ROBOT_NAME_PREFIX }],
        optionalServices: [UUIDS.service],
      });
    } catch (e) {
      throw mapError(e, 'Roboter auswählen');
    }
    return openSession(device);
  }

  async reconnect(deviceId: string): Promise<RobotSession | null> {
    let device = sessionsByDevice.get(deviceId);
    if (!device && typeof navigator.bluetooth?.getDevices === 'function') {
      try {
        device = (await navigator.bluetooth.getDevices()).find((d) => d.id === deviceId);
      } catch {
        device = undefined;
      }
    }
    if (!device) return null; // needs a user gesture + chooser
    return openSession(device);
  }
}

/** What the current browser can do, for the connection screen. */
export function browserInfo(): { name: string; isIos: boolean; isBluefy: boolean } {
  const ua = typeof navigator !== 'undefined' ? navigator.userAgent : '';
  const isIos = /iPhone|iPad|iPod/.test(ua) || (/Macintosh/.test(ua) && typeof document !== 'undefined' && 'ontouchend' in document);
  const isBluefy = /Bluefy/i.test(ua);
  let name = 'this browser';
  if (isBluefy) name = 'Bluefy';
  else if (/CriOS|Chrome/.test(ua)) name = 'Chrome';
  else if (/FxiOS|Firefox/.test(ua)) name = 'Firefox';
  else if (/Safari/.test(ua)) name = 'Safari';
  return { name, isIos, isBluefy };
}
