import { describe, expect, it } from "vitest";
import { parseBoard } from "../src/board";
import { renderBoard } from "../src/board_view";
import { renderPanels } from "../src/panels";
import { parseState } from "../src/state";
import { demoState, mapJson } from "./helpers";

const board = parseBoard(mapJson(5));
const raw = demoState();
const view = parseState(raw);

describe("renderBoard avec une partie", () => {
  const svg = renderBoard(board, { view });

  it("dessine une pile de flottes par case, avec son effectif", () => {
    const fleets = svg.querySelectorAll("g.fleet");
    expect(fleets).toHaveLength(view.fleets.length);
    const first = fleets[1]!;
    expect(first.getAttribute("data-player")).toBe("2");
    expect(first.querySelector("text")!.textContent).toBe("4");
  });

  it("dessine les troupes de chaque île occupée", () => {
    expect(svg.querySelectorAll("g.army")).toHaveLength(view.troops.size);
    const a = svg.querySelector('g.army[data-island="3"]')!;
    expect(a.getAttribute("data-player")).toBe("3");
    expect(a.querySelector("text")!.textContent).toBe("5");
  });

  it("dessine un badge par bâtiment, de la bonne sorte", () => {
    const expected = [...view.buildings.values()].flat().filter((b) => b !== null).length;
    expect(svg.querySelectorAll("g.building")).toHaveLength(expected);
    expect(svg.querySelectorAll('g.building[data-building="metropolis"]')).toHaveLength(1);
  });

  it("colore le contour des îles par leur propriétaire courant, pas celui de départ", () => {
    for (const [island, owner] of view.islandOwner) {
      expect(svg.querySelector(`.borders g[data-island="${island}"]`)!.getAttribute("data-owner")).toBe(String(owner));
    }
    const moved = parseState({ ...raw, island_owner: [[1, 5]] });
    const other = renderBoard(board, { view: moved });
    expect(other.querySelector('.borders g[data-island="1"]')!.getAttribute("data-owner")).toBe("5");
  });

  it("marque le Kraken, les figurines et les cornes ajoutées par Apollon", () => {
    expect(svg.querySelectorAll("g.kraken")).toHaveLength(1);
    expect(svg.querySelectorAll("g.figurine")).toHaveLength(1);
    const horns = board.tiles.filter((t) => t.horn).length + board.islands.reduce((n, i) => n + i.horns, 0) + [...view.extraProsperity.values()].reduce((a, b) => a + b, 0);
    expect(svg.querySelectorAll("circle.horn")).toHaveLength(horns);
  });

  it("plus de trois cornes sur une île : trois pastilles et le total, pas une rangée sans fin", () => {
    const many = parseState({ ...raw, extra_prosperity: [[13, 27]] });
    const svg = renderBoard(board, { view: many });
    const island13 = board.islands.find((i) => i.id === 13)!;
    const seaHorns = board.tiles.filter((t) => t.horn).length;
    const otherIslands = board.islands.filter((i) => i.id !== 13).reduce((n, i) => n + Math.min(i.horns, 3), 0);
    expect(svg.querySelectorAll("circle.horn")).toHaveLength(seaHorns + otherIslands + 3);
    expect(svg.querySelector(".horn-total")!.textContent).toBe(String(island13.horns + 27));
  });

  it("n'écrit pas de numéros d'îles en partie et entoure un combat", () => {
    expect(svg.querySelectorAll(".marks text")).toHaveLength(0);
    expect(svg.querySelectorAll("g.battle")).toHaveLength(0);
    const fight = parseState({ ...raw, battle: { _: "Battle", kind: "land", where: 2, attacker: 1, attackers: 2, defender: 2, deciding: null } });
    expect(renderBoard(board, { view: fight }).querySelectorAll("g.battle")).toHaveLength(1);
    const sea = parseState({ ...raw, battle: { _: "Battle", kind: "sea", where: [1, 1], attacker: 1, attackers: 2, defender: 2, deciding: null } });
    expect(renderBoard(board, { view: sea }).querySelectorAll("g.battle")).toHaveLength(1);
  });
});

describe("renderPanels", () => {
  const names = ["Ana", "Bob", "Chloé", "Dan", "Eve"];

  it("affiche cycle, phase, PO (les siens seulement) et à qui c'est de jouer", () => {
    const v = parseState({
      ...raw,
      turn_order: [3, 1, 2, 4, 5],
      bid_cursor: 0,
      players: (raw.players as Record<string, unknown>[]).map((p) => ({ ...p, gold: p.id === 1 ? 12 : null })),
    });
    const panels = renderPanels(v, { seat: 1, names });
    expect(panels.querySelector("h2.cycle")!.textContent).toBe("Cycle 7 — Offrandes");
    expect(panels.querySelector(".turn")!.textContent).toContain("Au tour de Chloé");
    const golds = [...panels.querySelectorAll("table.players tbody tr")].map((r) => r.querySelectorAll("td")[1]!.textContent);
    expect(golds).toEqual(["12", "?", "?", "?", "?"]);
    expect(panels.querySelector("tr.current")!.getAttribute("data-player")).toBe("3");
    expect(panels.textContent).toContain("Ana (vous)");
  });

  it("dit « à vous » quand c'est notre tour", () => {
    const v = parseState({ ...raw, turn_order: [2, 1], bid_cursor: 1 });
    const p = renderPanels(v, { seat: 1, names });
    expect(p.querySelector(".turn")!.classList.contains("mine")).toBe(true);
    expect(p.querySelector(".turn")!.textContent).toContain("À vous de jouer");
  });

  it("liste les dieux avec leurs offrandes, Apollon, les créatures et la pioche", () => {
    const v = parseState({ ...raw, bids: { zeus: { _: "Bid", player: 2, amount: 3 } }, apollo_order: [4, 1] });
    const p = renderPanels(v, { seat: 0, names });
    expect(p.querySelectorAll(".god")).toHaveLength(5);
    expect(p.querySelector('.god[data-god="zeus"]')!.textContent).toContain("Bob — 3 PO");
    expect(p.querySelector('.god[data-god="apollo"]')!.textContent).toContain("Dan → Ana");
    expect([...p.querySelectorAll(".track-slot")].map((e) => e.textContent)).toEqual(["4 POLes Grées", "3 POSirène", "2 POGéant"]);
    expect(p.textContent).toContain("Pioche : 12 · défausse : 0");
    expect(p.querySelector(".figurines")!.textContent).toContain("Méduse — île 1");
  });

  it("en phase d'actions, surligne le dieu qui joue ; en fin de partie, annonce les vainqueurs", () => {
    const acting = parseState({ ...raw, phase: "actions", action_order: [[3, "zeus"], [1, "ares"]], action_cursor: 1 });
    const p = renderPanels(acting, { seat: 0, names });
    expect(p.querySelector(".god.acting")!.getAttribute("data-god")).toBe("ares");
    expect(p.querySelector(".turn")!.textContent).toContain("Au tour de Ana — Arès");
    const done = parseState({ ...raw, phase: "finished", winners: [2, 4] });
    expect(renderPanels(done, { seat: 0, names }).querySelector(".turn")!.textContent).toBe("Victoire : Bob, Dan");
  });

  it("n'interprète jamais un nom de joueur comme du HTML", () => {
    const p = renderPanels(view, { seat: 0, names: ["<img src=x onerror=alert(1)>", null, null, null, null] });
    expect(p.querySelector("img")).toBeNull();
    expect(p.textContent).toContain("<img src=x");
  });
});
