// Browser compatibility layer: the sync engine only sees these interfaces.
// Implementations: WebBluetoothConnector (real BLE: Bluefy, Chrome, Edge) and
// SimulatorConnector (the desktop emulator's virtual robot over WebSocket).

export type ConnectorKind = 'ble' | 'simulator';

/** One open GATT session with a robot. */
export interface RobotSession {
  readonly kind: ConnectorKind;
  readonly name: string;
  /** Stable id of the device for reconnecting, if the browser exposes one. */
  readonly deviceId: string;
  /** Largest value for a single write-with-response we may assume (ATT MTU - 3), if known. */
  readonly maxWrite: number | null;
  readInfo(): Promise<Uint8Array>;
  readStatus(): Promise<Uint8Array>;
  /** Write with response; resolves after the peripheral confirmed the write. */
  write(channel: 'command' | 'data', frame: Uint8Array): Promise<void>;
  /** Subscribes to ACK and STATUS notifications. */
  subscribe(onAck: (frame: Uint8Array) => void, onStatus: (value: Uint8Array) => void): Promise<void>;
  onDisconnect(cb: () => void): void;
  disconnect(): Promise<void>;
  readonly connected: boolean;
}

export type Availability =
  | { ok: true }
  | { ok: false; reason: 'no-api' | 'no-adapter' | 'insecure-context' | 'unreachable'; detail: string };

export interface Connector {
  readonly kind: ConnectorKind;
  readonly label: string;
  availability(): Promise<Availability>;
  /** Shows the browser's device chooser (user gesture required) and connects. */
  pickAndConnect(): Promise<RobotSession>;
  /** Reconnects to a previously chosen device without a chooser, if possible. */
  reconnect(deviceId: string): Promise<RobotSession | null>;
}

export class TransportError extends Error {
  constructor(
    message: string,
    readonly code: 'cancelled' | 'not-found' | 'gatt' | 'disconnected' | 'unsupported' | 'security' | 'timeout',
  ) {
    super(message);
  }
}
