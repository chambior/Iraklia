// Journal de partie : les événements du serveur (`update.events`, types de
// core/include/iraklia/events.hpp) mis en phrases. Un type inconnu reste affiché, sous une forme
// générique : le journal ne perd jamais un événement.
import type { EngineObject } from "./protocol";
import { buildingName, creatureName, godName } from "./names";

export type PlayerName = (id: number) => string;

const UNITS: Record<string, [string, string]> = {
  fleet: ["flotte", "flottes"],
  troop: ["troupe", "troupes"],
  priest: ["Prêtre", "Prêtres"],
  philosopher: ["Philosophe", "Philosophes"],
};

const plural = (n: number, one: string, many: string): string => `${n} ${n > 1 ? many : one}`;
const po = (n: unknown): string => `${String(n)} PO`;

function place(kind: unknown, where: unknown): string {
  if (kind === "sea" && Array.isArray(where)) return `en mer (${where.join(", ")})`;
  return `sur l'île ${String(where)}`;
}

function at(where: unknown): string {
  return Array.isArray(where) ? `la case (${where.join(", ")})` : `l'île ${String(where)}`;
}

/** Les `Hex(x=1, y=2)` des détails du cœur deviennent `(1, 2)`. */
function tidy(detail: string): string {
  return detail.replace(/Hex\(x=(-?\d+), y=(-?\d+)\)/g, "($1, $2)");
}

export function describeEvent(e: EngineObject, name: PlayerName): string | null {
  const p = (key = "player"): string => name(Number(e[key]));
  switch (e._) {
    case "CycleStarted":
      return `— Cycle ${String(e.cycle)} — dieux : ${(e.gods as string[]).map(godName).join(", ")}`;
    case "IncomeReceived":
      return `${p()} reçoit ${po(e.amount)}.`;
    case "BidPlaced":
      return e.god === "apollo" ? `${p()} se tourne vers Apollon.` : `${p()} offre ${po(e.amount)} à ${godName(String(e.god))}.`;
    case "BidDisplaced":
      return `${p()} est délogé de ${godName(String(e.god))}.`;
    case "OfferingsPaid":
      return null; // détail comptable : les PO affichées suffisent
    case "ActionsStarted":
      return `Ordre des actions : ${(e.order as [number, string][]).map(([pl, g]) => `${name(pl)} (${godName(g)})`).join(", ")}.`;
    case "ApolloIncome":
      return e.prosperity_island
        ? `${p()} reçoit ${po(e.amount)} d'Apollon et bénit l'île ${String(e.prosperity_island)}.`
        : `${p()} reçoit ${po(e.amount)} d'Apollon.`;
    case "Recruited": {
      const [one, many] = UNITS[String(e.unit)] ?? [String(e.unit), String(e.unit)];
      return `${p()} recrute ${plural(Number(e.count), one, many)} (${po(e.cost)}).`;
    }
    case "Built":
      return `${p()} construit : ${buildingName(String(e.building))} sur l'île ${String(e.island)} (${po(e.cost)}).`;
    case "MetropolisCreated":
      return `${p()} fonde une Métropole sur l'île ${String(e.island)}.`;
    case "FleetsMoved": {
      const path = e.path as number[][];
      const to = path[path.length - 1];
      return `${p()} déplace des flottes de (${(e.origin as number[]).join(", ")}) vers (${to ? to.join(", ") : "?"}).`;
    }
    case "TroopsMoved":
      return `${p()} envoie ${plural(Number(e.count), "troupe", "troupes")} de l'île ${String(e.origin)} vers l'île ${String(e.destination)}.`;
    case "IslandCaptured":
      return `${p()} prend l'île ${String(e.island)}.`;
    case "BattleStarted":
      return `Combat ${place(e.kind, e.where)} : ${p("attacker")} (${String(e.attackers)}) attaque ${p("defender")}.`;
    case "AssaultResolved": {
      const bonus = Number(e.defense_bonus) ? ` +${String(e.defense_bonus)}` : "";
      return `Assaut ${place(e.kind, e.where)} : dés ${String(e.attacker_roll)} contre ${String(e.defender_roll)}${bonus} ; restent ${String(e.attackers_left)} attaquant(s), ${String(e.defenders_left)} défenseur(s).`;
    }
    case "RetreatOffered":
      return `${p()} peut battre en retraite ou tenir bon.`;
    case "Retreated":
      return `${p()} bat en retraite vers ${at(e.to)}.`;
    case "BattleEnded":
      return e.winner === null
        ? `Le combat ${place(e.kind, e.where)} s'achève sans vainqueur.`
        : `${p("winner")} remporte le combat ${place(e.kind, e.where)}${e.how === "retreat" ? " (retraite)" : ""}.`;
    case "CreatureBought":
      return `${p()} appelle ${creatureName(String(e.creature))} (${po(e.cost)}).`;
    case "CreatureEffect":
      return `${creatureName(String(e.creature))} : ${tidy(String(e.detail))}.`;
    case "TrackReplaced":
      return `${p()} remplace ${creatureName(String(e.discarded))} par ${e.drawn ? creatureName(String(e.drawn)) : "rien (pioche vide)"}.`;
    case "TurnEnded":
      return `${p()} termine son tour.`;
    case "GameWon":
      return `Victoire de ${(e.winners as number[]).map(name).join(" et ")} !`;
    default: {
      const fields = Object.entries(e)
        .filter(([k]) => k !== "_")
        .map(([k, v]) => `${k} ${JSON.stringify(v)}`)
        .join(", ");
      return `${e._}${fields ? ` (${fields})` : ""}`;
    }
  }
}

/** Journal borné : garde les `limit` dernières lignes. */
export class Journal {
  private lines: string[] = [];

  constructor(private readonly limit = 200) {}

  add(events: EngineObject[], name: PlayerName): void {
    for (const e of events) {
      const line = describeEvent(e, name);
      if (line) this.lines.push(line);
    }
    if (this.lines.length > this.limit) this.lines.splice(0, this.lines.length - this.limit);
  }

  clear(): void {
    this.lines = [];
  }

  /** Les lignes, de la plus récente à la plus ancienne. */
  recent(): string[] {
    return [...this.lines].reverse();
  }
}
