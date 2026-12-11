import { decode } from "@msgpack/msgpack";
import { describe, expect, it, vi } from "vitest";
import { Connection } from "../src/connection";
import type { ServerMessage } from "../src/protocol";
import { FakeSocket } from "./helpers";

function setup() {
  const sock = new FakeSocket();
  const messages: ServerMessage[] = [];
  const onClose = vi.fn();
  const onProtocolError = vi.fn();
  const conn = new Connection("ws://x", { onMessage: (m) => messages.push(m), onClose, onProtocolError }, () => sock);
  return { sock, conn, messages, onClose, onProtocolError };
}

describe("Connection", () => {
  it("s'ouvre en binaire arraybuffer et envoie des messages encodés", async () => {
    const { sock, conn } = setup();
    const opened = conn.open();
    sock.open();
    await opened;
    expect(sock.binaryType).toBe("arraybuffer");
    conn.send({ type: "get_board", players: 5 });
    expect(decode(sock.sent[0]!)).toEqual({ v: 1, type: "get_board", players: 5 });
  });

  it("refuse d'envoyer quand la connexion n'est pas ouverte", () => {
    const { conn } = setup();
    expect(() => conn.send({ type: "get_state" })).toThrow();
  });

  it("rejette open() si la connexion échoue", async () => {
    const { sock, conn } = setup();
    const opened = conn.open();
    sock.onerror?.({});
    await expect(opened).rejects.toThrow(/impossible/);
  });

  it("décode les messages et signale les messages invalides sans se fermer", async () => {
    const { sock, conn, messages, onProtocolError } = setup();
    const opened = conn.open();
    sock.open();
    await opened;
    sock.receive({ type: "pong", seq: 1 });
    sock.receive({ type: "nimporte" });
    sock.onmessage?.({ data: "du texte" });
    expect(messages).toEqual([{ type: "pong", seq: 1 }]);
    expect(onProtocolError).toHaveBeenCalledTimes(2);
    expect(conn.isOpen).toBe(true);
  });

  it("signale la fermeture", async () => {
    const { sock, conn, onClose } = setup();
    const opened = conn.open();
    sock.open();
    await opened;
    sock.close();
    expect(onClose).toHaveBeenCalledOnce();
    expect(conn.isOpen).toBe(false);
  });
});
