// Classement des actions légales envoyées par le serveur (message `legal`). Aucune règle ici : on
// regroupe seulement ce que le serveur dit légal pour que l'interface le propose. Chaque action
// renvoyée telle quelle au serveur (`action`) est donc légale ; le serveur la revérifie.
import type { EngineObject } from "./protocol";

export type Action = EngineObject;
export type HexKey = string; // "x,y"

export const hexKey = (h: readonly number[]): HexKey => `${h[0]},${h[1]}`;
export const parseHexKey = (k: HexKey): [number, number] => {
  const [x, y] = k.split(",").map(Number);
  return [x!, y!];
};

const isHex = (v: unknown): v is [number, number] => Array.isArray(v) && v.length === 2 && v.every((n) => typeof n === "number");

export interface BidOption {
  god: string;
  amounts: number[]; // croissant
}

export interface MoveOption {
  /** Nombre de flottes ou de troupes déplaçables, avec l'action correspondante. */
  count: number;
  action: Action;
}

/** Les actions légales d'un joueur, rangées par famille. */
export class LegalActions {
  readonly all: Action[];

  constructor(actions: Action[]) {
    this.all = actions;
  }

  get isEmpty(): boolean {
    return this.all.length === 0;
  }

  of(kind: string): Action[] {
    return this.all.filter((a) => a._ === kind);
  }

  has(kind: string): boolean {
    return this.all.some((a) => a._ === kind);
  }

  /** Offrandes : par dieu, les montants possibles (0 pour Apollon, gratuit). */
  bids(): BidOption[] {
    const byGod = new Map<string, Set<number>>();
    for (const a of this.of("PlaceBid")) {
      const god = String(a.god);
      const set = byGod.get(god) ?? new Set<number>();
      set.add(Number(a.amount));
      byGod.set(god, set);
    }
    return [...byGod].map(([god, amounts]) => ({ god, amounts: [...amounts].sort((x, y) => x - y) }));
  }

  bid(god: string, amount: number): Action | undefined {
    return this.of("PlaceBid").find((a) => a.god === god && a.amount === amount);
  }

  /** Fin de tour : une action par île qu'Apollon peut bénir (ou une seule, sans île). */
  endTurns(): Action[] {
    return this.of("EndTurn");
  }

  /** Cases de mer où l'on peut recruter une flotte, avec l'action correspondante. */
  recruitFleetCells(): Map<HexKey, Action> {
    const out = new Map<HexKey, Action>();
    for (const a of this.of("RecruitFleets")) {
      const seas = a.seas as unknown[];
      if (seas.length === 1 && isHex(seas[0])) out.set(hexKey(seas[0]), a);
    }
    return out;
  }

  /** Îles où l'on peut recruter une troupe. */
  recruitTroopIslands(): Map<number, Action> {
    const out = new Map<number, Action>();
    for (const a of this.of("RecruitTroops")) {
      const islands = a.islands as number[];
      if (islands.length === 1) out.set(islands[0]!, a);
    }
    return out;
  }

  /** Prêtres et Philosophes : une action par variante (les Philosophes précisent leurs Métropoles). */
  recruitPriests(): Action[] {
    return this.of("RecruitPriests");
  }
  recruitPhilosophers(): Action[] {
    return this.of("RecruitPhilosophers");
  }

  /** Constructions possibles, par île. */
  builds(): Map<number, Action[]> {
    return groupBy(this.of("Build"), (a) => Number(a.island));
  }

  /** Déplacements de flottes : par case de départ puis par case d'arrivée, les variantes par effectif. */
  fleetMoves(): Map<HexKey, Map<HexKey, MoveOption[]>> {
    const out = new Map<HexKey, Map<HexKey, MoveOption[]>>();
    for (const a of this.of("MoveFleets")) {
      const steps = a.steps as { to: unknown }[];
      const last = steps[steps.length - 1]?.to;
      if (!isHex(a.origin) || !isHex(last)) continue;
      const from = hexKey(a.origin);
      const dests = out.get(from) ?? new Map<HexKey, MoveOption[]>();
      const options = dests.get(hexKey(last)) ?? [];
      options.push({ count: Number(a.count), action: a });
      dests.set(hexKey(last), options);
      out.set(from, dests);
    }
    for (const dests of out.values()) for (const options of dests.values()) keepShortestPerCount(options);
    return out;
  }

  /** Déplacements de troupes : par île de départ puis d'arrivée, les variantes par effectif. */
  troopMoves(): Map<number, Map<number, MoveOption[]>> {
    const out = new Map<number, Map<number, MoveOption[]>>();
    for (const a of this.of("MoveTroops")) {
      const from = Number(a.origin);
      const dests = out.get(from) ?? new Map<number, MoveOption[]>();
      const options = dests.get(Number(a.destination)) ?? [];
      options.push({ count: Number(a.count), action: a });
      dests.set(Number(a.destination), options);
      out.set(from, dests);
    }
    for (const dests of out.values()) for (const options of dests.values()) options.sort((x, y) => x.count - y.count);
    return out;
  }

  /** Métropole due après une conquête : une action par île possible (et bâtiments retirés). */
  foundMetropolis(): Map<number, Action[]> {
    return groupBy(this.of("FoundMetropolis"), (a) => Number(a.metropolis_island));
  }

  retreats(): Action[] {
    return this.of("Retreat");
  }
  stand(): Action | undefined {
    return this.of("Stand")[0];
  }

  /** Achats de créatures : les variantes (cibles, paramètres) de chaque case de la piste. */
  creatureOffers(): Map<number, Action[]> {
    return groupBy(this.of("BuyCreature"), (a) => Number(a.slot));
  }
  replaceCreatures(): Map<number, Action> {
    return new Map(this.of("ReplaceCreature").map((a) => [Number(a.slot), a] as const));
  }
}

function groupBy<K, T>(items: T[], key: (t: T) => K): Map<K, T[]> {
  const out = new Map<K, T[]>();
  for (const it of items) {
    const k = key(it);
    const list = out.get(k);
    if (list) list.push(it);
    else out.set(k, [it]);
  }
  return out;
}

/** Pour un même effectif et une même arrivée, garde le chemin le plus court, par effectif croissant. */
function keepShortestPerCount(options: MoveOption[]): void {
  const best = new Map<number, MoveOption>();
  for (const o of options) {
    const len = (o.action.steps as unknown[]).length;
    const cur = best.get(o.count);
    if (!cur || len < (cur.action.steps as unknown[]).length) best.set(o.count, o);
  }
  options.splice(0, options.length, ...[...best.values()].sort((x, y) => x.count - y.count));
}

/** Texte lisible d'un paramètre quelconque d'une action (cases, îles, listes, objets imbriqués). */
export function describeValue(v: unknown): string {
  if (v === null || v === undefined) return "aucun";
  if (isHex(v)) return `case (${v[0]}, ${v[1]})`;
  if (Array.isArray(v)) return v.length === 0 ? "aucun" : v.map(describeValue).join(" ; ");
  if (typeof v === "object") return describeFields(v as Record<string, unknown>);
  return String(v);
}

const FIELD_LABELS: Record<string, string> = {
  island: "île",
  origin: "départ",
  destination: "arrivée",
  target: "cible",
  slot: "emplacement",
  count: "nombre",
  creature: "créature",
  building: "bâtiment",
  remove: "retirer",
  metropolis_island: "Métropole sur l'île",
  start: "départ",
  path: "chemin",
  take_from: "prendre à",
  fleets: "flottes",
  troops: "troupes",
  priests: "prêtres",
  philosophers: "philosophes",
  pushes: "repousse",
  moves: "déplacements",
  pick: "choix",
  effect: "effet",
  to: "vers",
  steps: "pas",
  pickup: "ramasse",
  drop: "dépose",
};

function describeFields(o: Record<string, unknown>): string {
  const parts: string[] = [];
  for (const [k, v] of Object.entries(o)) {
    if (k === "_" || k === "player" || v === null || (Array.isArray(v) && v.length === 0)) continue;
    parts.push(`${FIELD_LABELS[k] ?? k} ${describeValue(v)}`);
  }
  return parts.join(", ");
}

/** Description d'un effet de créature (les paramètres de `BuyCreature.effect`). */
export function describeEffect(effect: unknown): string {
  if (effect === null || typeof effect !== "object") return "";
  return describeFields(effect as Record<string, unknown>) || "sans paramètre";
}
