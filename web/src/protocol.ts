// Protocole Iraklia v1 : enveloppes MessagePack `{v, type, ...}` (voir docs/protocol.md).
// Référence côté serveur : server/src/iraklia/protocol.py.
import { decode as unpack, encode as pack } from "@msgpack/msgpack";

export const PROTOCOL_VERSION = 1;

/** Objet du moteur : `{"_": "NomDeClasse", champs…}`. Les actions et événements gardent ce format. */
export type EngineObject = { _: string; [field: string]: unknown };

export type ClientMessage =
  | { type: "ping"; seq: number }
  | { type: "get_board"; players: number }
  | { type: "join"; room: string; name: string; players: number; token?: string }
  | { type: "action"; action: EngineObject }
  | { type: "get_state" }
  | { type: "legal_actions" };

export type ServerMessage =
  | { type: "pong"; seq: number }
  | { type: "error"; reason: string }
  | { type: "board"; board: unknown }
  | { type: "joined"; room: string; seat: number; token: string; seats: (string | null)[]; started: boolean }
  | { type: "lobby"; room: string; seats: (string | null)[]; started: boolean }
  | { type: "update"; events: EngineObject[]; state: unknown }
  | { type: "legal"; player: number; actions: EngineObject[]; truncated: boolean };

export class ProtocolError extends Error {}

/** Encode un message client (ajoute la version). Les champs `undefined` sont retirés. */
export function encodeMessage(msg: ClientMessage): Uint8Array {
  const clean = Object.fromEntries(Object.entries(msg).filter(([, v]) => v !== undefined));
  return pack({ v: PROTOCOL_VERSION, ...clean });
}

function isRecord(x: unknown): x is Record<string, unknown> {
  return typeof x === "object" && x !== null && !Array.isArray(x);
}

function seatList(x: unknown, what: string): (string | null)[] {
  if (!Array.isArray(x) || !x.every((s) => s === null || typeof s === "string")) {
    throw new ProtocolError(`${what} : liste de places invalide`);
  }
  return x as (string | null)[];
}

function str(m: Record<string, unknown>, key: string, type: string): string {
  const v = m[key];
  if (typeof v !== "string") throw new ProtocolError(`${type} : champ « ${key} » texte attendu`);
  return v;
}

function int(m: Record<string, unknown>, key: string, type: string): number {
  const v = m[key];
  if (typeof v !== "number" || !Number.isInteger(v)) {
    throw new ProtocolError(`${type} : champ « ${key} » entier attendu`);
  }
  return v;
}

function bool(m: Record<string, unknown>, key: string, type: string): boolean {
  const v = m[key];
  if (typeof v !== "boolean") throw new ProtocolError(`${type} : champ « ${key} » booléen attendu`);
  return v;
}

/** Décode et valide un message du serveur ; lève `ProtocolError` s'il est mal formé. */
export function decodeMessage(data: ArrayBuffer | Uint8Array): ServerMessage {
  let raw: unknown;
  try {
    raw = unpack(data);
  } catch (e) {
    throw new ProtocolError(`MessagePack invalide : ${(e as Error).message}`);
  }
  if (!isRecord(raw)) throw new ProtocolError("message : map attendue");
  if (raw.v !== PROTOCOL_VERSION) throw new ProtocolError(`version de protocole non supportée : ${String(raw.v)}`);
  const type = raw.type;
  if (typeof type !== "string") throw new ProtocolError("message : « type » manquant");
  switch (type) {
    case "pong":
      return { type, seq: int(raw, "seq", type) };
    case "error":
      return { type, reason: str(raw, "reason", type) };
    case "board":
      return { type, board: raw.board };
    case "joined":
      return {
        type,
        room: str(raw, "room", type),
        seat: int(raw, "seat", type),
        token: str(raw, "token", type),
        seats: seatList(raw.seats, type),
        started: bool(raw, "started", type),
      };
    case "lobby":
      return {
        type,
        room: str(raw, "room", type),
        seats: seatList(raw.seats, type),
        started: bool(raw, "started", type),
      };
    case "legal": {
      const actions = raw.actions;
      if (!Array.isArray(actions) || !actions.every((a) => isRecord(a) && typeof a._ === "string")) {
        throw new ProtocolError("legal : « actions » invalide");
      }
      return { type, player: int(raw, "player", type), actions: actions as EngineObject[], truncated: bool(raw, "truncated", type) };
    }
    case "update": {
      const events = raw.events;
      if (!Array.isArray(events) || !events.every(isRecord)) throw new ProtocolError("update : « events » invalide");
      return { type, events: events as EngineObject[], state: raw.state };
    }
    default:
      throw new ProtocolError(`type de message inconnu : ${type}`);
  }
}
