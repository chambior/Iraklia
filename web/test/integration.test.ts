// @vitest-environment node
// Contre un vrai serveur Iraklia (module C++ compilé). Ignoré s'il n'est pas disponible :
// voir README.md (venv `server/.venv` et cible `iraklia_core`).
import { type ChildProcess, spawn } from "node:child_process";
import { existsSync } from "node:fs";
import { createServer } from "node:net";
import { resolve } from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { parseBoard } from "../src/board";
import { parseState } from "../src/state";
import { Connection } from "../src/connection";
import type { ServerMessage } from "../src/protocol";

const root = resolve(__dirname, "../..");
const python = resolve(root, "server/.venv/bin/python");
const core = existsSync(resolve(root, "build-core/bindings"));
const available = existsSync(python) && core;

function freePort(): Promise<number> {
  return new Promise((ok, fail) => {
    const s = createServer();
    s.listen(0, "127.0.0.1", () => {
      const { port } = s.address() as { port: number };
      s.close(() => ok(port));
    });
    s.on("error", fail);
  });
}

async function client(url: string) {
  const inbox: ServerMessage[] = [];
  const waiters: (() => void)[] = [];
  const conn = new Connection(url, {
    onMessage: (m) => {
      inbox.push(m);
      waiters.splice(0).forEach((w) => w());
    },
    onClose: () => {},
    onProtocolError: (e) => {
      throw e;
    },
  });
  await conn.open();
  const next = async <T extends ServerMessage["type"]>(type: T): Promise<Extract<ServerMessage, { type: T }>> => {
    const deadline = Date.now() + 5000;
    for (;;) {
      const i = inbox.findIndex((m) => m.type === type);
      if (i >= 0) return inbox.splice(i, 1)[0] as Extract<ServerMessage, { type: T }>;
      if (Date.now() > deadline) throw new Error(`pas de message ${type}`);
      await new Promise<void>((r) => {
        waiters.push(r);
        setTimeout(r, 100);
      });
    }
  };
  return { conn, next };
}

describe.skipIf(!available)("contre un vrai serveur", () => {
  let server: ChildProcess;
  let url: string;

  beforeAll(async () => {
    const port = await freePort();
    url = `ws://127.0.0.1:${port}`;
    server = spawn(python, ["-m", "iraklia.server", "--no-game-logs", "--port", String(port)], {
      cwd: resolve(root, "server"),
      stdio: ["ignore", "ignore", "pipe"],
    });
    for (let i = 0; i < 50; i++) {
      try {
        const { conn } = await client(url);
        conn.close();
        return;
      } catch {
        await new Promise((r) => setTimeout(r, 100));
      }
    }
    throw new Error("le serveur ne démarre pas");
  }, 20000);

  afterAll(() => {
    server?.kill();
  });

  it.each([2, 3, 4, 5])("envoie la carte à %i joueurs, lisible par le client", async (players) => {
    const { conn, next } = await client(url);
    conn.send({ type: "get_board", players });
    const board = parseBoard((await next("board")).board);
    expect(board.players).toBe(players);
    conn.close();
  });

  it("rejoint un salon, reçoit un jeton, puis reprend sa place avec ce jeton", async () => {
    const a = await client(url);
    a.conn.send({ type: "join", room: "integ", name: "Ana", players: 2 });
    const joined = await a.next("joined");
    expect(joined.seat).toBe(1);
    expect(joined.seats).toEqual(["Ana", null]);
    expect(joined.started).toBe(false);
    a.conn.close();

    const again = await client(url);
    again.conn.send({ type: "join", room: "integ", name: "", players: 2, token: joined.token });
    const back = await again.next("joined");
    expect(back.seat).toBe(1);
    expect(back.token).toBe(joined.token);
    again.conn.close();
  });

  it("démarre la partie quand le salon est plein et envoie l'état à chacun", async () => {
    const a = await client(url);
    const b = await client(url);
    a.conn.send({ type: "join", room: "duel", name: "Ana", players: 2 });
    await a.next("joined");
    b.conn.send({ type: "join", room: "duel", name: "Bob", players: 2 });
    const joinedB = await b.next("joined");
    expect(joinedB.seat).toBe(2);
    const updA = await a.next("update");
    const updB = await b.next("update");
    expect(updA.events.length).toBeGreaterThan(0);
    expect(updB.state).toMatchObject({ cycle: 1, phase: "offerings" });
    // La vraie vue du serveur est comprise par le client : l'or des autres est caché.
    const view = parseState(updB.state);
    expect(view.players.map((p) => p.gold !== null)).toEqual([false, true]);
    expect(view.godsVisible.length).toBeGreaterThanOrEqual(3);
    a.conn.close();
    b.conn.close();
  });

  it("refuse un nom pris", async () => {
    const a = await client(url);
    a.conn.send({ type: "join", room: "nom", name: "Ana", players: 3 });
    await a.next("joined");
    const b = await client(url);
    b.conn.send({ type: "join", room: "nom", name: "Ana", players: 3 });
    expect((await b.next("error")).reason).toMatch(/nom/);
    a.conn.close();
    b.conn.close();
  });
});
