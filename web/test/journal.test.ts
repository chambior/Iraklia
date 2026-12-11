import { describe, expect, it } from "vitest";
import { Journal, describeEvent } from "../src/journal";

const name = (id: number) => ["Ana", "Bob", "Chloé"][id - 1] ?? `J${id}`;
const d = (e: Record<string, unknown>) => describeEvent({ _: "?", ...e } as { _: string }, name);

describe("describeEvent", () => {
  it.each([
    [{ _: "CycleStarted", cycle: 3, turn_order: [1, 2], gods: ["zeus", "ares"], creatures: [] }, "— Cycle 3 — dieux : Zeus, Arès"],
    [{ _: "IncomeReceived", player: 1, amount: 4 }, "Ana reçoit 4 PO."],
    [{ _: "BidPlaced", player: 2, god: "poseidon", amount: 3 }, "Bob offre 3 PO à Poséidon."],
    [{ _: "BidPlaced", player: 2, god: "apollo", amount: 0 }, "Bob se tourne vers Apollon."],
    [{ _: "BidDisplaced", player: 1, god: "zeus" }, "Ana est délogé de Zeus."],
    [{ _: "ActionsStarted", order: [[2, "ares"], [1, "apollo"]] }, "Ordre des actions : Bob (Arès), Ana (Apollon)."],
    [{ _: "ApolloIncome", player: 1, amount: 4, prosperity_island: 2 }, "Ana reçoit 4 PO d'Apollon et bénit l'île 2."],
    [{ _: "ApolloIncome", player: 1, amount: 1, prosperity_island: null }, "Ana reçoit 1 PO d'Apollon."],
    [{ _: "Recruited", player: 1, unit: "troop", count: 2, cost: 2 }, "Ana recrute 2 troupes (2 PO)."],
    [{ _: "Recruited", player: 1, unit: "priest", count: 1, cost: 4 }, "Ana recrute 1 Prêtre (4 PO)."],
    [{ _: "Built", player: 2, island: 4, slot: 0, building: "temple", cost: 2 }, "Bob construit : Temple sur l'île 4 (2 PO)."],
    [{ _: "MetropolisCreated", player: 2, island: 4 }, "Bob fonde une Métropole sur l'île 4."],
    [{ _: "FleetsMoved", player: 1, origin: [1, 4], path: [[2, 4], [3, 4]] }, "Ana déplace des flottes de (1, 4) vers (3, 4)."],
    [{ _: "TroopsMoved", player: 1, origin: 3, destination: 5, count: 1 }, "Ana envoie 1 troupe de l'île 3 vers l'île 5."],
    [{ _: "IslandCaptured", player: 1, island: 5 }, "Ana prend l'île 5."],
    [{ _: "BattleStarted", kind: "land", where: 5, attacker: 1, attackers: 3, defender: 2 }, "Combat sur l'île 5 : Ana (3) attaque Bob."],
    [{ _: "AssaultResolved", kind: "sea", where: [2, 2], attacker_roll: 2, defender_roll: 1, defense_bonus: 1, attackers_left: 2, defenders_left: 0, attacker: 1, defender: 2 }, "Assaut en mer (2, 2) : dés 2 contre 1 +1 ; restent 2 attaquant(s), 0 défenseur(s)."],
    [{ _: "RetreatOffered", player: 2, options: [7] }, "Bob peut battre en retraite ou tenir bon."],
    [{ _: "Retreated", player: 2, to: 7 }, "Bob bat en retraite vers l'île 7."],
    [{ _: "Retreated", player: 2, to: [1, 1] }, "Bob bat en retraite vers la case (1, 1)."],
    [{ _: "BattleEnded", kind: "land", where: 5, winner: 1, how: "elimination" }, "Ana remporte le combat sur l'île 5."],
    [{ _: "BattleEnded", kind: "sea", where: [0, 0], winner: 2, how: "retreat" }, "Bob remporte le combat en mer (0, 0) (retraite)."],
    [{ _: "BattleEnded", kind: "land", where: 5, winner: null, how: "elimination" }, "Le combat sur l'île 5 s'achève sans vainqueur."],
    [{ _: "CreatureBought", player: 3, creature: "griffin", slot: 0, cost: 4 }, "Chloé appelle Griffon (4 PO)."],
    [{ _: "CreatureEffect", player: 3, creature: "kraken", detail: "Kraken en Hex(x=5, y=-8), 2 flotte(s) détruite(s)" }, "Kraken : Kraken en (5, -8), 2 flotte(s) détruite(s)."],
    [{ _: "TrackReplaced", player: 1, slot: 0, discarded: "sphinx", drawn: "harpy" }, "Ana remplace Sphinx par Harpie."],
    [{ _: "TrackReplaced", player: 1, slot: 0, discarded: "sphinx", drawn: null }, "Ana remplace Sphinx par rien (pioche vide)."],
    [{ _: "TurnEnded", player: 2 }, "Bob termine son tour."],
    [{ _: "GameWon", winners: [1, 3] }, "Victoire de Ana et Chloé !"],
  ])("%o", (event, text) => {
    expect(d(event)).toBe(text);
  });

  it("n'affiche pas le détail des paiements d'offrandes", () => {
    expect(d({ _: "OfferingsPaid", payments: [[1, 3]] })).toBeNull();
  });

  it("garde un événement inconnu sous une forme générique", () => {
    expect(d({ _: "TitanAwakens", island: 3 })).toBe('TitanAwakens (island 3)');
    expect(d({ _: "Rien" })).toBe("Rien");
  });
});

describe("Journal", () => {
  it("garde l'ordre (le plus récent d'abord), saute les événements muets et reste borné", () => {
    const j = new Journal(3);
    j.add([{ _: "TurnEnded", player: 1 }, { _: "OfferingsPaid", payments: [] }, { _: "TurnEnded", player: 2 }], name);
    expect(j.recent()).toEqual(["Bob termine son tour.", "Ana termine son tour."]);
    j.add([{ _: "IncomeReceived", player: 3, amount: 1 }, { _: "GameWon", winners: [3] }], name);
    expect(j.recent()).toEqual(["Victoire de Chloé !", "Chloé reçoit 1 PO.", "Bob termine son tour."]);
    j.clear();
    expect(j.recent()).toEqual([]);
  });
});
