import { describe, expect, it } from "vitest";
import { StateError, actingGod, actor, bidder, currentPlayer, parseState } from "../src/state";
import { demoState } from "./helpers";

describe("parseState", () => {
  it("lit l'état de démonstration", () => {
    const v = parseState(demoState());
    expect(v.cycle).toBe(7);
    expect(v.phase).toBe("offerings");
    expect(v.players).toHaveLength(5);
    expect(v.players[0]).toEqual({ id: 1, gold: 12, priests: 1, philosophers: 1 });
    expect(v.islandOwner.get(4)).toBe(4);
    expect(v.buildings.get(2)).toEqual(["fortress", "temple", "metropolis"]);
    expect(v.fleets).toHaveLength(11);
    expect(v.fleets[1]).toEqual({ x: 1, y: 1, player: 2, count: 4 });
    expect(v.troops.get(3)).toEqual({ player: 3, count: 5 });
    expect(v.extraProsperity.get(13)).toBe(1);
    expect(v.creatureTrack).toEqual(["fates", "siren", "giant"]);
    expect(v.figurines).toEqual([{ creature: "medusa", player: 1, island: 1 }]);
    expect(v.kraken).toEqual([5, 8]);
    expect(v.godsVisible).toEqual(["ares", "zeus", "poseidon", "athena"]);
    expect(v.battle).toBeNull();
  });

  it("accepte {} pour les dictionnaires vides et un joueur dont l'or est caché", () => {
    const d = demoState();
    const v = parseState({ ...d, fleets: {}, troops: {}, extra_prosperity: {}, players: [{ _: "PlayerState", id: 2, gold: null, priests: 0, philosophers: 0 }] });
    expect(v.fleets).toEqual([]);
    expect(v.troops.size).toBe(0);
    expect(v.players[0]!.gold).toBeNull();
  });

  it("lit un combat, des offrandes, un dieu délogé et les ordres", () => {
    const d = demoState();
    const v = parseState({
      ...d,
      phase: "actions",
      bids: { zeus: { _: "Bid", player: 2, amount: 3 } },
      displaced: [4, "ares", 2],
      action_order: [[3, "zeus"], [1, "apollo"]],
      action_cursor: 1,
      battle: { _: "Battle", kind: "sea", where: [2, 2], attacker: 1, attackers: 3, defender: 2, deciding: 2 },
    });
    expect(v.bids.get("zeus")).toEqual({ player: 2, amount: 3 });
    expect(v.displaced).toEqual({ player: 4, god: "ares", amount: 2 });
    expect(v.battle).toEqual({ kind: "sea", where: [2, 2], attacker: 1, attackers: 3, defender: 2, deciding: 2 });
    expect(actor(v)).toBe(2); // celui qui tranche le combat
    expect(actingGod(v)).toBe("apollo");
    expect(currentPlayer(v)).toBe(2);
  });

  it("qui doit miser : le joueur délogé d'abord, sinon le curseur de l'ordre des offrandes", () => {
    const d = demoState();
    expect(bidder(parseState({ ...d, turn_order: [3, 1, 2], bid_cursor: 1 }))).toBe(1);
    expect(bidder(parseState({ ...d, turn_order: [3, 1, 2], bid_cursor: 1, displaced: [5, "zeus", 1] }))).toBe(5);
    expect(bidder(parseState({ ...d, phase: "actions" }))).toBeNull();
    expect(currentPlayer(parseState({ ...d, phase: "finished", winners: [2] }))).toBeNull();
  });

  it("Métropole due : absente des anciens serveurs (0) ; quand elle est due, ce joueur a la main", () => {
    expect(parseState(demoState()).pendingMetropolis).toBe(0);
    const v = parseState({ ...demoState(), turn_order: [3, 1], bid_cursor: 0, pending_metropolis: 2 });
    expect(v.pendingMetropolis).toBe(2);
    expect(currentPlayer(v)).toBe(2);
    expect(() => parseState({ ...demoState(), pending_metropolis: "2" })).toThrow(StateError);
  });

  it.each([
    ["phase inconnue", { phase: "dodo" }],
    ["cycle absent", { cycle: undefined }],
    ["joueurs invalides", { players: [{ id: "x" }] }],
    ["flottes invalides", { fleets: [[[1, 1]]] }],
    ["combat de type inconnu", { battle: { kind: "air", where: 1, attacker: 1, attackers: 1, defender: 2, deciding: null } }],
    ["dictionnaire non vide en objet", { troops: { a: 1 } }],
  ])("refuse : %s", (_nom, patch) => {
    expect(() => parseState({ ...demoState(), ...patch })).toThrow(StateError);
  });

  it("refuse autre chose qu'un objet", () => {
    expect(() => parseState(null)).toThrow(StateError);
    expect(() => parseState([])).toThrow(StateError);
  });
});
