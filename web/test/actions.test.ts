import { describe, expect, it } from "vitest";
import { LegalActions, describeEffect, describeValue, hexKey, parseHexKey } from "../src/actions";
import { scenes } from "./helpers";

const S = scenes();
const legal = (name: string) => new LegalActions(S[name]!.actions);

describe("LegalActions", () => {
  it("offrandes : montants croissants par dieu, Apollon gratuit, et retrouve l'action", () => {
    const l = legal("bids");
    const bids = l.bids();
    expect(bids.map((b) => b.god)).toContain("apollo");
    expect(bids.find((b) => b.god === "apollo")!.amounts).toEqual([0]);
    for (const b of bids) {
      expect([...b.amounts]).toEqual([...b.amounts].sort((x, y) => x - y));
      for (const amount of b.amounts) expect(l.bid(b.god, amount)).toMatchObject({ _: "PlaceBid", god: b.god, amount });
    }
    expect(l.bid("zeus", 999)).toBeUndefined();
    expect(l.bids().reduce((n, b) => n + b.amounts.length, 0)).toBe(l.all.length);
  });

  it("recrutement : une case de mer ou une île par action", () => {
    const fleets = legal("fleets");
    expect(fleets.recruitFleetCells().size).toBe(fleets.of("RecruitFleets").length);
    for (const [key, a] of fleets.recruitFleetCells()) expect(hexKey((a.seas as number[][])[0]!)).toBe(key);
    const troops = legal("troops");
    expect([...troops.recruitTroopIslands().keys()]).toEqual(troops.of("RecruitTroops").map((a) => (a.islands as number[])[0]));
  });

  it("déplacements de troupes : par départ puis arrivée, effectifs croissants", () => {
    const moves = legal("troops").troopMoves();
    expect(moves.size).toBeGreaterThan(0);
    let total = 0;
    for (const [from, dests] of moves) {
      for (const [to, options] of dests) {
        expect(options.map((o) => o.count)).toEqual([...options.map((o) => o.count)].sort((a, b) => a - b));
        for (const o of options) {
          expect(o.action).toMatchObject({ _: "MoveTroops", origin: from, destination: to, count: o.count });
          total++;
        }
      }
    }
    expect(total).toBe(legal("troops").of("MoveTroops").length);
  });

  it("déplacements de flottes : chemin le plus court pour chaque effectif", () => {
    const moves = legal("fleets").fleetMoves();
    expect(moves.size).toBeGreaterThan(0);
    for (const [from, dests] of moves) {
      for (const [to, options] of dests) {
        expect(new Set(options.map((o) => o.count)).size).toBe(options.length);
        for (const o of options) {
          const steps = o.action.steps as { to: number[] }[];
          expect(hexKey(o.action.origin as number[])).toBe(from);
          expect(hexKey(steps[steps.length - 1]!.to)).toBe(to);
        }
      }
    }
  });

  it("constructions par île, prêtres, philosophes, créatures, remplacement", () => {
    const l = legal("replace");
    expect(l.builds().size).toBeGreaterThan(0);
    for (const [island, list] of l.builds()) for (const a of list) expect(a.island).toBe(island);
    expect(l.recruitPriests().length).toBeGreaterThan(0);
    expect([...l.replaceCreatures().keys()]).toEqual([0, 1, 2]);
    expect(legal("philosophers").recruitPhilosophers().length).toBeGreaterThan(0);
    expect(legal("priests").creatureOffers().size).toBeGreaterThan(0);
  });

  it("combat : tenir bon ou battre en retraite ; Apollon : une fin de tour par île", () => {
    const b = legal("battle");
    expect(b.stand()).toMatchObject({ _: "Stand" });
    expect(b.retreats()).toHaveLength(1);
    const ends = legal("apollo").endTurns();
    expect(ends.map((a) => a.apollo_island)).toEqual([1, 2]);
  });

  it("Métropole due : variantes par île", () => {
    const l = legal("metropolis");
    const metro = l.foundMetropolis();
    expect([...metro.keys()].sort()).toEqual([1, 2, 6, 8]);
    for (const [island, list] of metro) for (const a of list) expect(a.metropolis_island).toBe(island);
    expect([...metro.values()].reduce((n, v) => n + v.length, 0)).toBe(l.all.length);
  });

  it("une liste vide est vide", () => {
    expect(new LegalActions([]).isEmpty).toBe(true);
    expect(new LegalActions([]).bids()).toEqual([]);
  });

  it("toute situation ne contient que des types d'action connus du client", () => {
    const known = new Set(["PlaceBid", "EndTurn", "RecruitFleets", "RecruitTroops", "RecruitPriests", "RecruitPhilosophers", "Build", "MoveFleets", "MoveTroops", "Retreat", "Stand", "BuyCreature", "ReplaceCreature", "FoundMetropolis"]);
    for (const [name, scene] of Object.entries(S)) {
      for (const a of scene.actions) expect(known.has(a._), `${name} : ${a._}`).toBe(true);
    }
  });
});

describe("descriptions", () => {
  it("décrit cases, îles et listes", () => {
    expect(describeValue([3, 4])).toBe("case (3, 4)");
    expect(describeValue(null)).toBe("aucun");
    expect(describeValue([])).toBe("aucun");
    expect(describeValue(5)).toBe("5");
  });
  it("décrit un effet de créature sans le joueur ni les champs vides", () => {
    expect(describeEffect({ _: "DryadEffect", target: 1 })).toBe("cible 1");
    expect(describeEffect({ _: "SirenEffect", take_from: null, target: [1, 5] })).toBe("cible case (1, 5)");
    expect(describeEffect({ _: "FatesEffect" })).toBe("sans paramètre");
    expect(describeEffect(null)).toBe("");
    expect(describeEffect({ _: "GiantEffect", island: 2, slot: 0 })).toBe("île 2, emplacement 0");
  });
  it("hexKey et son inverse", () => {
    expect(parseHexKey(hexKey([-2, 7]))).toEqual([-2, 7]);
  });
});
