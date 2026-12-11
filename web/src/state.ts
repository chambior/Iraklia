// État de partie tel que le serveur l'envoie (`update.state`, vue du joueur ; format dans
// core/src/json_io.cpp `state_view`). Les dictionnaires à clés non textuelles arrivent en listes
// de paires `[clé, valeur]`, ou en `{}` quand ils sont vides. Le client ne fait que lire cet état.
import type { Hex } from "./board";

export type Phase = "offerings" | "actions" | "finished";

export interface PlayerInfo {
  id: number;
  gold: number | null; // null pour les autres joueurs
  priests: number;
  philosophers: number;
}

export interface Bid {
  player: number;
  amount: number;
}

export interface FigurineInfo {
  creature: string;
  player: number;
  island: number;
}

export interface BattleInfo {
  kind: "sea" | "land";
  where: Hex | number; // case de mer ou île
  attacker: number;
  attackers: number;
  defender: number;
  deciding: number | null;
}

export interface FleetStack {
  x: number;
  y: number;
  player: number;
  count: number;
}

export interface GameView {
  cycle: number;
  phase: Phase;
  players: PlayerInfo[];
  islandOwner: Map<number, number>;
  buildings: Map<number, (string | null)[]>; // l'emplacement i est sur la case i de l'île
  extraProsperity: Map<number, number>;
  fleets: FleetStack[];
  troops: Map<number, { player: number; count: number }>;
  creatureTrack: (string | null)[];
  creatureDraw: number;
  creatureDiscard: string[];
  godsVisible: string[];
  godsHidden: number;
  bids: Map<string, Bid>;
  turnOrder: number[];
  bidCursor: number;
  displaced: { player: number; god: string; amount: number } | null;
  actionOrder: { player: number; god: string }[];
  actionCursor: number;
  apolloOrder: number[];
  battle: BattleInfo | null;
  figurines: FigurineInfo[];
  kraken: Hex | null;
  winners: number[];
  turn: { recruited: number; templeDiscountUsed: number };
  /** Joueur qui doit fonder la Métropole due après une conquête (0 : personne). */
  pendingMetropolis: number;
}

export class StateError extends Error {}

type Rec = Record<string, unknown>;

function rec(x: unknown, what: string): Rec {
  if (typeof x !== "object" || x === null || Array.isArray(x)) throw new StateError(`${what} : objet attendu`);
  return x as Rec;
}
function arr(x: unknown, what: string): unknown[] {
  if (!Array.isArray(x)) throw new StateError(`${what} : liste attendue`);
  return x;
}
function int(x: unknown, what: string): number {
  if (typeof x !== "number" || !Number.isInteger(x)) throw new StateError(`${what} : entier attendu`);
  return x;
}
function text(x: unknown, what: string): string {
  if (typeof x !== "string") throw new StateError(`${what} : texte attendu`);
  return x;
}
function hex(x: unknown, what: string): Hex {
  const p = arr(x, what);
  return [int(p[0], what), int(p[1], what)];
}
function ints(x: unknown, what: string): number[] {
  return arr(x, what).map((v) => int(v, what));
}
/** Liste de paires `[clé, valeur]`, ou `{}` pour un dictionnaire vide. */
function pairs(x: unknown, what: string): [unknown, unknown][] {
  if (!Array.isArray(x)) {
    if (typeof x === "object" && x !== null && Object.keys(x).length === 0) return [];
    throw new StateError(`${what} : liste de paires attendue`);
  }
  return x.map((p) => {
    const pair = arr(p, what);
    if (pair.length !== 2) throw new StateError(`${what} : paire attendue`);
    return [pair[0], pair[1]];
  });
}
function nullableText(x: unknown, what: string): string | null {
  return x === null ? null : text(x, what);
}

export function parseState(data: unknown): GameView {
  const d = rec(data, "état");
  const phase = text(d.phase, "phase");
  if (phase !== "offerings" && phase !== "actions" && phase !== "finished") {
    throw new StateError(`phase inconnue : ${phase}`);
  }
  const players = arr(d.players, "players").map((o): PlayerInfo => {
    const p = rec(o, "joueur");
    return {
      id: int(p.id, "joueur.id"),
      gold: p.gold === null ? null : int(p.gold, "joueur.gold"),
      priests: int(p.priests, "joueur.priests"),
      philosophers: int(p.philosophers, "joueur.philosophers"),
    };
  });

  const islandOwner = new Map(pairs(d.island_owner, "island_owner").map(([k, v]) => [int(k, "île"), int(v, "propriétaire")]));
  const buildings = new Map(
    pairs(d.buildings, "buildings").map(([k, v]) => [
      int(k, "île"),
      arr(v, "emplacements").map((s) => nullableText(s, "bâtiment")),
    ]),
  );
  const extraProsperity = new Map(pairs(d.extra_prosperity, "extra_prosperity").map(([k, v]) => [int(k, "île"), int(v, "marqueurs")]));
  const fleets = pairs(d.fleets, "fleets").map(([k, v]): FleetStack => {
    const [x, y] = hex(k, "case de mer");
    const s = arr(v, "flotte");
    return { x, y, player: int(s[0], "flotte.joueur"), count: int(s[1], "flotte.nombre") };
  });
  const troops = new Map(
    pairs(d.troops, "troops").map(([k, v]) => {
      const s = arr(v, "troupes");
      return [int(k, "île"), { player: int(s[0], "troupes.joueur"), count: int(s[1], "troupes.nombre") }] as const;
    }),
  );

  const bids = new Map(
    Object.entries(rec(d.bids, "bids")).map(([god, v]) => {
      const b = rec(v, "offrande");
      return [god, { player: int(b.player, "offrande.joueur"), amount: int(b.amount, "offrande.montant") }] as const;
    }),
  );

  let displaced: GameView["displaced"] = null;
  if (d.displaced !== null) {
    const s = arr(d.displaced, "displaced");
    displaced = { player: int(s[0], "displaced"), god: text(s[1], "displaced"), amount: int(s[2], "displaced") };
  }

  let battle: BattleInfo | null = null;
  if (d.battle !== null) {
    const b = rec(d.battle, "battle");
    const kind = text(b.kind, "battle.kind");
    if (kind !== "sea" && kind !== "land") throw new StateError(`type de combat inconnu : ${kind}`);
    battle = {
      kind,
      where: kind === "sea" ? hex(b.where, "battle.where") : int(b.where, "battle.where"),
      attacker: int(b.attacker, "battle.attacker"),
      attackers: int(b.attackers, "battle.attackers"),
      defender: int(b.defender, "battle.defender"),
      deciding: b.deciding === null ? null : int(b.deciding, "battle.deciding"),
    };
  }

  const turn = rec(d.turn, "turn");
  return {
    cycle: int(d.cycle, "cycle"),
    phase,
    players,
    islandOwner,
    buildings,
    extraProsperity,
    fleets,
    troops,
    creatureTrack: arr(d.creature_track, "creature_track").map((c) => nullableText(c, "créature")),
    creatureDraw: int(d.creature_draw, "creature_draw"),
    creatureDiscard: arr(d.creature_discard, "creature_discard").map((c) => text(c, "créature")),
    godsVisible: arr(d.gods_visible, "gods_visible").map((g) => text(g, "dieu")),
    godsHidden: int(d.gods_hidden, "gods_hidden"),
    bids,
    turnOrder: ints(d.turn_order, "turn_order"),
    bidCursor: int(d.bid_cursor, "bid_cursor"),
    displaced,
    actionOrder: arr(d.action_order, "action_order").map((o) => {
      const s = arr(o, "action_order");
      return { player: int(s[0], "action_order"), god: text(s[1], "action_order") };
    }),
    actionCursor: int(d.action_cursor, "action_cursor"),
    apolloOrder: ints(d.apollo_order, "apollo_order"),
    battle,
    figurines: arr(d.figurines, "figurines").map((o): FigurineInfo => {
      const f = rec(o, "figurine");
      return { creature: text(f.creature, "figurine"), player: int(f.player, "figurine"), island: int(f.island, "figurine") };
    }),
    kraken: d.kraken === null ? null : hex(d.kraken, "kraken"),
    winners: ints(d.winners, "winners"),
    turn: { recruited: int(turn.recruited, "turn.recruited"), templeDiscountUsed: int(turn.temple_discount_used, "turn.temple_discount_used") },
    // absent des serveurs plus anciens : personne
    pendingMetropolis: d.pending_metropolis === undefined ? 0 : int(d.pending_metropolis, "pending_metropolis"),
  };
}

/** Joueur qui doit miser (phase des offrandes), s'il y en a un. */
export function bidder(v: GameView): number | null {
  if (v.phase !== "offerings") return null;
  if (v.displaced) return v.displaced.player;
  return v.turnOrder[v.bidCursor] ?? null;
}

/** Joueur qui doit agir (phase d'actions) : celui qui tranche un combat, sinon le joueur du dieu. */
export function actor(v: GameView): number | null {
  if (v.phase !== "actions") return null;
  if (v.battle?.deciding != null) return v.battle.deciding;
  return v.actionOrder[v.actionCursor]?.player ?? null;
}

/** Dieu du joueur qui agit. */
export function actingGod(v: GameView): string | null {
  if (v.phase !== "actions") return null;
  return v.actionOrder[v.actionCursor]?.god ?? null;
}

/** Joueur dont c'est le tour, quelle que soit la phase (la Métropole due passe avant tout). */
export function currentPlayer(v: GameView): number | null {
  if (v.pendingMetropolis > 0) return v.pendingMetropolis;
  return bidder(v) ?? actor(v);
}
