// Connexion WebSocket au serveur : encode/décode les messages, rien d'autre.
// (La reconnexion avec jeton vient au jalon d.)
import { type ClientMessage, ProtocolError, type ServerMessage, decodeMessage, encodeMessage } from "./protocol";

export interface SocketLike {
  binaryType: string;
  readyState: number;
  send(data: Uint8Array): void;
  close(): void;
  onopen: ((ev: unknown) => void) | null;
  onclose: ((ev: unknown) => void) | null;
  onerror: ((ev: unknown) => void) | null;
  onmessage: ((ev: { data: unknown }) => void) | null;
}

export type SocketFactory = (url: string) => SocketLike;

export const OPEN = 1;

export interface ConnectionEvents {
  onMessage(msg: ServerMessage): void;
  onClose(): void;
  onProtocolError(error: ProtocolError): void;
}

export class Connection {
  private socket: SocketLike | null = null;

  constructor(
    private readonly url: string,
    private readonly events: ConnectionEvents,
    private readonly factory: SocketFactory = (u) => new WebSocket(u) as unknown as SocketLike,
  ) {}

  get isOpen(): boolean {
    return this.socket?.readyState === OPEN;
  }

  open(): Promise<void> {
    return new Promise((resolve, reject) => {
      const ws = this.factory(this.url);
      ws.binaryType = "arraybuffer";
      this.socket = ws;
      ws.onopen = () => resolve();
      ws.onerror = () => reject(new Error(`connexion impossible à ${this.url}`));
      ws.onclose = () => {
        if (this.socket === ws) this.socket = null;
        this.events.onClose();
      };
      ws.onmessage = (ev) => {
        if (!(ev.data instanceof ArrayBuffer) && !(ev.data instanceof Uint8Array)) {
          this.events.onProtocolError(new ProtocolError("message binaire attendu"));
          return;
        }
        try {
          this.events.onMessage(decodeMessage(ev.data));
        } catch (e) {
          if (e instanceof ProtocolError) this.events.onProtocolError(e);
          else throw e;
        }
      };
    });
  }

  send(msg: ClientMessage): void {
    if (!this.socket || this.socket.readyState !== OPEN) throw new Error("connexion fermée");
    this.socket.send(encodeMessage(msg));
  }

  close(): void {
    this.socket?.close();
  }
}
