import { decode } from "@msgpack/msgpack";
import { beforeEach, describe, expect, it } from "vitest";
import { App } from "../src/app";
import { defaultServerUrl } from "../src/main";
import { loadSeat } from "../src/storage";
import { FakeSocket, demoState, mapJson } from "./helpers";

function mount() {
  document.body.innerHTML = '<div id="app"></div>';
  const root = document.getElementById("app")!;
  const sock = new FakeSocket();
  const storage = window.localStorage;
  storage.clear();
  new App(root, { defaultUrl: "ws://test", storage, factory: () => sock });
  const form = root.querySelector("form")!;
  const set = (name: string, value: string) => ((form.elements.namedItem(name) as HTMLInputElement).value = value);
  const flush = () => new Promise((r) => setTimeout(r, 0));
  return { root, sock, storage, form, set, flush };
}

describe("App", () => {
  beforeEach(() => localStorage.clear());

  it("rejoint un salon, garde le jeton et affiche les places et la carte", async () => {
    const { root, sock, storage, form, set, flush } = mount();
    set("room", "salle");
    set("name", "Ana");
    set("players", "5");
    form.dispatchEvent(new Event("submit", { cancelable: true }));
    sock.open();
    await flush();
    const sent = sock.sent.map((b) => decode(b));
    expect(sent).toEqual([
      { v: 1, type: "join", room: "salle", name: "Ana", players: 5 },
      { v: 1, type: "get_board", players: 5 },
    ]);

    sock.receive({ type: "joined", room: "salle", seat: 2, token: "tok", seats: ["X", "Ana", null, null, null], started: false });
    sock.receive({ type: "board", board: mapJson(5) });
    expect(root.querySelector(".status")!.textContent).toContain("joueur 2");
    expect(root.querySelectorAll(".seats li")).toHaveLength(5);
    expect(root.querySelectorAll(".board polygon")).toHaveLength(91);
    expect(loadSeat(storage, "ws://test", "salle")).toEqual({ token: "tok", seat: 2, name: "Ana", players: 5 });

    sock.receive({ type: "lobby", room: "salle", seats: ["X", "Ana", "Y", null, null], started: false });
    expect(root.querySelector(".seats li:nth-child(3)")!.textContent).toContain("Y");
  });

  it("affiche la partie à chaque update, dans un sens comme dans l'autre (carte avant ou après l'état)", async () => {
    for (const boardFirst of [true, false]) {
      const { root, sock, form, set, flush } = mount();
      set("name", "Ana");
      form.dispatchEvent(new Event("submit", { cancelable: true }));
      sock.open();
      await flush();
      sock.receive({ type: "joined", room: "salle", seat: 1, token: "t", seats: ["Ana", "Bob", "C", "D", "E"], started: true });
      const board = () => sock.receive({ type: "board", board: mapJson(5) });
      const update = () => sock.receive({ type: "update", events: [], state: demoState() });
      if (boardFirst) { board(); update(); } else { update(); board(); }
      expect(root.querySelectorAll("g.fleet")).toHaveLength(11);
      expect(root.querySelector(".info .cycle")!.textContent).toBe("Cycle 7 - offrandes");
      expect(root.querySelector(".info")!.textContent).toContain("Ana (vous)");
      expect(root.querySelectorAll(".track .god-row")).toHaveLength(5);
      // un second update remplace le premier
      sock.receive({ type: "update", events: [], state: { ...demoState(), cycle: 8 } });
      expect(root.querySelector(".info .cycle")!.textContent).toBe("Cycle 8 - offrandes");
      expect(root.querySelectorAll(".board")).toHaveLength(1);
    }
  });

  it("signale un état illisible sans planter", async () => {
    const { root, sock, form, set, flush } = mount();
    set("name", "Ana");
    form.dispatchEvent(new Event("submit", { cancelable: true }));
    sock.open();
    await flush();
    sock.receive({ type: "update", events: [], state: { phase: "dodo" } });
    expect(root.querySelector(".status")!.textContent).toContain("État illisible");
  });

  it("affiche une erreur du serveur", async () => {
    const { root, sock, form, set, flush } = mount();
    set("name", "Ana");
    form.dispatchEvent(new Event("submit", { cancelable: true }));
    sock.open();
    await flush();
    sock.receive({ type: "error", reason: "salon complet" });
    const status = root.querySelector(".status")!;
    expect(status.textContent).toContain("salon complet");
    expect(status.classList.contains("error")).toBe(true);
  });

  it("refuse un nom de salon invalide sans se connecter", async () => {
    const { root, sock, form, set, flush } = mount();
    set("room", "pas valide !");
    set("name", "Ana");
    form.dispatchEvent(new Event("submit", { cancelable: true }));
    await flush();
    expect(root.querySelector(".status")!.textContent).toContain("invalide");
    expect(sock.readyState).toBe(0);
  });

  it("« Voir la carte » ne rejoint aucun salon", async () => {
    const { root, sock, flush } = mount();
    root.querySelector<HTMLButtonElement>("button[name=preview]")!.click();
    sock.open();
    await flush();
    expect(sock.sent.map((b) => decode(b))).toEqual([{ v: 1, type: "get_board", players: 5 }]);
  });
});

describe("defaultServerUrl", () => {
  it("développement : port du serveur local", () => {
    expect(defaultServerUrl({ hostname: "pc", protocol: "http:", href: "http://pc:5173/" } as Location, true)).toBe("ws://pc:39039");
  });
  it("production : wss relatif à la page", () => {
    expect(defaultServerUrl({ hostname: "h", protocol: "https:", href: "https://h/iraklia/" } as Location, false)).toBe("wss://h/iraklia/ws");
  });
});
