import { decode } from "@msgpack/msgpack";
import { describe, expect, it } from "vitest";
import { App, RECONNECT_DELAYS, type Timers } from "../src/app";
import { invitation } from "../src/main";
import { loadSeat, saveSeat } from "../src/storage";
import { FakeSocket, demoState, mapJson } from "./helpers";

class ManualTimers implements Timers {
  pending: { fn: () => void; ms: number; id: number }[] = [];
  private next = 1;
  set(fn: () => void, ms: number): unknown {
    const id = this.next++;
    this.pending.push({ fn, ms, id });
    return id;
  }
  clear(handle: unknown): void {
    this.pending = this.pending.filter((t) => t.id !== handle);
  }
  /** Déclenche la prochaine minuterie ; renvoie son délai. */
  fire(): number {
    const t = this.pending.shift();
    if (!t) throw new Error("aucune minuterie");
    t.fn();
    return t.ms;
  }
}

const flush = () => new Promise((r) => setTimeout(r, 0));

function mount(opts: { initial?: { room?: string; players?: number } } = {}) {
  document.body.innerHTML = '<div id="app"></div>';
  const root = document.getElementById("app")!;
  const sockets: FakeSocket[] = [];
  const timers = new ManualTimers();
  const titles: string[] = [];
  const app = new App(root, {
    defaultUrl: "ws://test",
    storage: localStorage,
    factory: () => {
      const s = new FakeSocket();
      sockets.push(s);
      return s;
    },
    timers,
    pageUrl: "https://jeu.example/iraklia/?x=1#a",
    setTitle: (t) => titles.push(t),
    ...opts,
  });
  const form = root.querySelector("form")!;
  const set = (name: string, value: string) => ((form.elements.namedItem(name) as HTMLInputElement).value = value);
  const sent = (i: number) => sockets[i]!.sent.map((b) => decode(b) as Record<string, unknown>);
  const status = () => root.querySelector(".status")!.textContent ?? "";
  const join = async (name = "Ana") => {
    set("name", name);
    set("room", "salle");
    form.dispatchEvent(new Event("submit", { cancelable: true }));
    await flush();
    sockets[sockets.length - 1]!.open();
    await flush();
  };
  return { app, root, sockets, timers, titles, form, set, sent, status, join };
}

/** Joueur 1 d'une partie à 5 en cours. */
async function inGame() {
  localStorage.clear();
  const m = mount();
  await m.join();
  const s = m.sockets[0]!;
  s.receive({ type: "joined", room: "salle", seat: 1, token: "tok1", seats: ["Ana", "Bob", "C", "D", "E"], started: true });
  s.receive({ type: "board", board: mapJson(5) });
  s.receive({ type: "update", events: [{ _: "TurnEnded", player: 2 }], state: { ...demoState(), turn_order: [1, 2], bid_cursor: 0 } });
  return m;
}

describe("reconnexion", () => {
  it("après une coupure, se reconnecte et reprend sa place avec le jeton", async () => {
    const m = await inGame();
    expect(loadSeat(localStorage, "ws://test", "salle")?.token).toBe("tok1");
    m.sockets[0]!.close(); // coupure
    expect(m.status()).toContain("nouvelle tentative dans 1 s");
    expect(m.root.querySelector(".act")!.childElementCount).toBe(0); // plus d'action en attente
    expect(m.timers.fire()).toBe(1000);
    await flush();
    expect(m.sockets).toHaveLength(2);
    m.sockets[1]!.open();
    await flush();
    expect(m.sent(1)).toEqual([
      { v: 1, type: "join", room: "salle", name: "Ana", players: 5, token: "tok1" },
      { v: 1, type: "get_board", players: 5 },
    ]);
    m.sockets[1]!.receive({ type: "joined", room: "salle", seat: 1, token: "tok1", seats: ["Ana", "Bob", "C", "D", "E"], started: true });
    m.sockets[1]!.receive({ type: "update", events: [], state: demoState() });
    expect(m.status()).toContain("Partie en cours");
    expect(m.root.querySelectorAll("g.fleet").length).toBeGreaterThan(0);
  });

  it("attend de plus en plus longtemps entre les tentatives, puis plafonne", async () => {
    const m = await inGame();
    m.sockets[0]!.close();
    const delays: number[] = [];
    for (let i = 0; i < RECONNECT_DELAYS.length + 2; i++) {
      delays.push(m.timers.fire());
      await flush();
      const s = m.sockets[m.sockets.length - 1]!;
      s.onerror?.({}); // le serveur ne répond pas
      s.close();
      await flush();
    }
    expect(delays).toEqual([...RECONNECT_DELAYS, 15, 15].map((s) => s * 1000));
    expect(m.timers.pending).toHaveLength(1); // une seule tentative programmée à la fois
  });

  it("le compteur repart de zéro après une reconnexion réussie", async () => {
    const m = await inGame();
    m.sockets[0]!.close();
    m.timers.fire();
    await flush();
    m.sockets[1]!.onerror?.({});
    m.sockets[1]!.close();
    await flush();
    expect(m.timers.fire()).toBe(2000);
    await flush();
    m.sockets[2]!.open();
    await flush();
    m.sockets[2]!.close();
    expect(m.timers.fire()).toBe(1000);
  });

  it("quitter : pas de reconnexion, la place est gardée et se reprend avec le jeton", async () => {
    const m = await inGame();
    m.root.querySelector<HTMLButtonElement>(".room-bar button.secondary")!.click();
    expect(m.timers.pending).toHaveLength(0);
    expect(m.form.hidden).toBe(false);
    expect(m.form.querySelector("button[name=join]")!.textContent).toBe("Reprendre ma place");
    expect(m.status()).toContain("votre place vous attend");
    m.form.dispatchEvent(new Event("submit", { cancelable: true }));
    await flush();
    m.sockets[1]!.open();
    await flush();
    expect(m.sent(1)[0]).toMatchObject({ type: "join", token: "tok1" });
  });

  it("jeton refusé (serveur redémarré) : on l'oublie et on le dit", async () => {
    localStorage.clear();
    saveSeat(localStorage, "ws://test", "salle", { token: "vieux", seat: 2, name: "Ana", players: 3 });
    const m = mount();
    m.form.dispatchEvent(new Event("submit", { cancelable: true }));
    await flush();
    m.sockets[0]!.open();
    await flush();
    expect(m.sent(0)[0]).toMatchObject({ type: "join", token: "vieux", players: 3 });
    m.sockets[0]!.receive({ type: "error", reason: "jeton inconnu pour ce salon" });
    expect(loadSeat(localStorage, "ws://test", "salle")).toBeNull();
    expect(m.status()).toContain("ancienne place n'existe plus");
    expect(m.form.querySelector("button[name=join]")!.textContent).toBe("Rejoindre");
    expect(m.timers.pending).toHaveLength(0);
  });

  it("au chargement, propose de reprendre la place gardée pour ce salon", () => {
    localStorage.clear();
    saveSeat(localStorage, "ws://test", "duel", { token: "t", seat: 2, name: "Zoé", players: 2 });
    const m = mount({ initial: { room: "duel" } });
    expect((m.form.elements.namedItem("name") as HTMLInputElement).value).toBe("Zoé");
    expect((m.form.elements.namedItem("players") as HTMLSelectElement).value).toBe("2");
    expect(m.form.querySelector("button[name=join]")!.textContent).toBe("Reprendre ma place");
    m.set("room", "autre");
    (m.form.elements.namedItem("room") as HTMLInputElement).dispatchEvent(new Event("input"));
    expect(m.form.querySelector("button[name=join]")!.textContent).toBe("Rejoindre");
  });

  it("une coupure avant d'avoir une place ne relance rien", async () => {
    localStorage.clear();
    const m = mount();
    await m.join();
    m.sockets[0]!.close();
    expect(m.status()).toBe("Connexion fermée.");
    expect(m.timers.pending).toHaveLength(0);
  });
});

describe("finitions", () => {
  it("journal, titre « à vous », barre du salon et lien d'invitation", async () => {
    const m = await inGame();
    expect(m.root.querySelector(".journal li")!.textContent).toBe("Bob termine son tour.");
    expect(m.titles.at(-1)).toBe("● À vous — Iraklia");
    expect(m.form.hidden).toBe(true);
    expect(m.root.querySelector(".room-bar")!.textContent).toContain("Salon « salle » — joueur 1");
    expect(m.app.inviteLink()).toBe("https://jeu.example/iraklia/?salon=salle&joueurs=5");
    m.sockets[0]!.receive({ type: "update", events: [{ _: "TurnEnded", player: 1 }], state: { ...demoState(), turn_order: [2, 1], bid_cursor: 0 } });
    expect(m.titles.at(-1)).toBe("Iraklia");
    expect([...m.root.querySelectorAll(".journal li")].map((l) => l.textContent)).toEqual(["Ana (vous) termine son tour.", "Bob termine son tour."]);
  });

  it("salle d'attente : dit combien de joueurs manquent", async () => {
    localStorage.clear();
    const m = mount();
    await m.join();
    m.sockets[0]!.receive({ type: "joined", room: "salle", seat: 2, token: "t", seats: ["X", "Ana", null], started: false });
    expect(m.status()).toContain("En attente de 1 joueur(s)");
  });

  it("dernier arrivant : le salon est complet, puis la partie est annoncée dès le premier état", async () => {
    localStorage.clear();
    const m = mount();
    await m.join();
    m.sockets[0]!.receive({ type: "joined", room: "salle", seat: 2, token: "t", seats: ["X", "Ana"], started: false });
    expect(m.status()).toContain("Le salon est complet");
    m.sockets[0]!.receive({ type: "update", events: [], state: demoState() });
    expect(m.status()).toBe("Partie en cours — vous êtes le joueur 2.");
  });

  it("lit un lien d'invitation", () => {
    expect(invitation("?salon=duel&joueurs=2")).toEqual({ room: "duel", players: 2 });
    expect(invitation("?salon=pas%20valide&joueurs=9")).toEqual({});
    expect(invitation("")).toEqual({});
  });
});
