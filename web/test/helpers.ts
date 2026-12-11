import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { encode } from "@msgpack/msgpack";
import type { SocketLike } from "../src/connection";

/** Carte du serveur (`server/src/iraklia/maps/<n>p.json`), la même que celle du client C++. */
export function mapJson(players: number): unknown {
  return JSON.parse(readFileSync(resolve(__dirname, `../../server/src/iraklia/maps/${players}p.json`), "utf8"));
}

/** Message serveur tel qu'il arrive sur le fil. */
export function wire(msg: Record<string, unknown>): ArrayBuffer {
  const bytes = encode({ v: 1, ...msg });
  return bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength) as ArrayBuffer;
}

export class FakeSocket implements SocketLike {
  binaryType = "blob";
  readyState = 0;
  sent: Uint8Array[] = [];
  onopen: ((ev: unknown) => void) | null = null;
  onclose: ((ev: unknown) => void) | null = null;
  onerror: ((ev: unknown) => void) | null = null;
  onmessage: ((ev: { data: unknown }) => void) | null = null;
  send(data: Uint8Array): void {
    this.sent.push(data);
  }
  close(): void {
    this.readyState = 3;
    this.onclose?.({});
  }
  // Côté « serveur » du test :
  open(): void {
    this.readyState = 1;
    this.onopen?.({});
  }
  receive(msg: Record<string, unknown>): void {
    this.onmessage?.({ data: wire(msg) });
  }
}

import { readFileSync as readFile } from "node:fs";

/** État « avec un peu de tout » (généré par `tools/demo_state.py` sur la carte à 5 joueurs). */
export function demoState(): Record<string, unknown> {
  return JSON.parse(readFile(resolve(__dirname, "fixtures/demo5.json"), "utf8"));
}

import type { Action } from "../src/actions";

export interface Scene {
  players: number;
  seed: number;
  player: number;
  truncated: boolean;
  actions: Action[];
}

/** Listes d'actions légales réelles par situation (voir fixtures/make_legal_fixtures.py). */
export function scenes(): Record<string, Scene> {
  return JSON.parse(readFile(resolve(__dirname, "fixtures/legal.json"), "utf8"));
}
