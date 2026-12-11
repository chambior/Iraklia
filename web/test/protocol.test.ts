import { decode, encode } from "@msgpack/msgpack";
import { describe, expect, it } from "vitest";
import { ProtocolError, decodeMessage, encodeMessage } from "../src/protocol";
import { wire } from "./helpers";

describe("encodeMessage", () => {
  it("ajoute la version et garde les champs", () => {
    const out = decode(encodeMessage({ type: "join", room: "salle", name: "Ana", players: 4 }));
    expect(out).toEqual({ v: 1, type: "join", room: "salle", name: "Ana", players: 4 });
  });

  it("retire un jeton absent mais garde un jeton présent", () => {
    const sans = decode(encodeMessage({ type: "join", room: "s", name: "A", players: 5, token: undefined })) as object;
    expect("token" in sans).toBe(false);
    const avec = decode(encodeMessage({ type: "join", room: "s", name: "A", players: 5, token: "abc" })) as { token: string };
    expect(avec.token).toBe("abc");
  });

  it("encode une action avec son nom de classe", () => {
    const action = { _: "PlaceBid", player: 2, god: "zeus", amount: 3 };
    expect(decode(encodeMessage({ type: "action", action }))).toEqual({ v: 1, type: "action", action });
  });

  it("encode get_board, get_state et ping", () => {
    expect(decode(encodeMessage({ type: "get_board", players: 3 }))).toEqual({ v: 1, type: "get_board", players: 3 });
    expect(decode(encodeMessage({ type: "get_state" }))).toEqual({ v: 1, type: "get_state" });
    expect(decode(encodeMessage({ type: "ping", seq: 7 }))).toEqual({ v: 1, type: "ping", seq: 7 });
    expect(decode(encodeMessage({ type: "legal_actions" }))).toEqual({ v: 1, type: "legal_actions" });
  });
});

describe("decodeMessage", () => {
  it("décode joined", () => {
    const msg = decodeMessage(wire({ type: "joined", room: "s", seat: 2, token: "t", seats: ["A", null], started: false }));
    expect(msg).toEqual({ type: "joined", room: "s", seat: 2, token: "t", seats: ["A", null], started: false });
  });

  it("décode lobby, pong, error, board", () => {
    expect(decodeMessage(wire({ type: "lobby", room: "s", seats: [null, "B"], started: true }))).toMatchObject({ type: "lobby", started: true });
    expect(decodeMessage(wire({ type: "pong", seq: 3 }))).toEqual({ type: "pong", seq: 3 });
    expect(decodeMessage(wire({ type: "error", reason: "non" }))).toEqual({ type: "error", reason: "non" });
    expect(decodeMessage(wire({ type: "board", board: { version: 1 } }))).toEqual({ type: "board", board: { version: 1 } });
  });

  it("décode update avec événements et état", () => {
    const msg = decodeMessage(wire({ type: "update", events: [{ _: "BidPlaced", player: 1 }], state: { cycle: 1 } }));
    expect(msg).toEqual({ type: "update", events: [{ _: "BidPlaced", player: 1 }], state: { cycle: 1 } });
  });

  it("décode legal", () => {
    const actions = [{ _: "EndTurn", player: 1, apollo_island: null }];
    expect(decodeMessage(wire({ type: "legal", player: 1, actions, truncated: false }))).toEqual({ type: "legal", player: 1, actions, truncated: false });
  });

  it("accepte un Uint8Array", () => {
    expect(decodeMessage(new Uint8Array(encode({ v: 1, type: "pong", seq: 1 })))).toEqual({ type: "pong", seq: 1 });
  });

  it.each([
    ["version inconnue", { v: 2, type: "pong", seq: 1 }],
    ["version absente", { type: "pong", seq: 1 }],
    ["type absent", { v: 1 }],
    ["type inconnu", { v: 1, type: "zzz" }],
    ["champ manquant", { v: 1, type: "joined", room: "s" }],
    ["mauvais type de champ", { v: 1, type: "pong", seq: "1" }],
    ["places invalides", { v: 1, type: "lobby", room: "s", seats: [1], started: false }],
    ["événements invalides", { v: 1, type: "update", events: [1], state: {} }],
    ["actions légales invalides", { v: 1, type: "legal", player: 1, actions: [{ x: 1 }], truncated: false }],
    ["legal sans troncature", { v: 1, type: "legal", player: 1, actions: [] }],
  ])("refuse : %s", (_nom, body) => {
    const bytes = encode(body);
    expect(() => decodeMessage(bytes)).toThrow(ProtocolError);
  });

  it("refuse un message qui n'est pas une map ou pas du MessagePack", () => {
    expect(() => decodeMessage(encode([1, 2]))).toThrow(ProtocolError);
    expect(() => decodeMessage(new Uint8Array([0xc1]))).toThrow(ProtocolError);
  });
});
