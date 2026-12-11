// Modèle et géométrie du plateau (format : docs/board.md). Le client n'en déduit aucune règle :
// il dessine ce que le serveur envoie.

export type Hex = readonly [x: number, y: number];

export interface Tile {
  x: number;
  y: number;
  land: boolean;
  island: number; // 0 en mer
  horn: boolean; // corne d'abondance en mer
}

export interface Island {
  id: number;
  tiles: Hex[];
  horns: number;
  owner: number; // joueur de départ (0 = neutre)
}

export interface Board {
  players: number;
  tiles: Tile[];
  islands: Island[];
  fleets: { player: number; x: number; y: number }[];
  armies: { player: number; island: number }[];
}

export class BoardError extends Error {}

type Rec = Record<string, unknown>;

function rec(x: unknown, what: string): Rec {
  if (typeof x !== "object" || x === null || Array.isArray(x)) throw new BoardError(`${what} : objet attendu`);
  return x as Rec;
}

function list(x: unknown, what: string): unknown[] {
  if (!Array.isArray(x)) throw new BoardError(`${what} : liste attendue`);
  return x;
}

function int(x: unknown, what: string): number {
  if (typeof x !== "number" || !Number.isInteger(x)) throw new BoardError(`${what} : entier attendu`);
  return x;
}

/** Valide une carte reçue (message `board`) ou lue dans `maps/*.json`. */
export function parseBoard(data: unknown): Board {
  const d = rec(data, "carte");
  if (d.version !== 1) throw new BoardError("version de carte non supportée");
  const tiles = list(d.tiles, "tiles").map((t, i): Tile => {
    const r = rec(t, `tiles[${i}]`);
    const x = int(r.x, `tiles[${i}].x`);
    const y = int(r.y, `tiles[${i}].y`);
    if (r.kind === "land") return { x, y, land: true, island: int(r.island, `tiles[${i}].island`), horn: false };
    if (r.kind === "sea") return { x, y, land: false, island: 0, horn: r.horn === true };
    throw new BoardError(`tiles[${i}] : type de case inconnu`);
  });
  const islands = list(d.islands, "islands").map((o, i): Island => {
    const r = rec(o, `islands[${i}]`);
    return {
      id: int(r.id, `islands[${i}].id`),
      horns: int(r.horns, `islands[${i}].horns`),
      owner: int(r.owner, `islands[${i}].owner`),
      tiles: list(r.tiles, `islands[${i}].tiles`).map((c): Hex => {
        const p = list(c, "case d'île");
        return [int(p[0], "x"), int(p[1], "y")];
      }),
    };
  });
  const fleets = list(d.fleets, "fleets").map((o, i) => {
    const r = rec(o, `fleets[${i}]`);
    return { player: int(r.player, "player"), x: int(r.x, "x"), y: int(r.y, "y") };
  });
  const armies = list(d.armies, "armies").map((o, i) => {
    const r = rec(o, `armies[${i}]`);
    return { player: int(r.player, "player"), island: int(r.island, "island") };
  });
  return { players: int(d.players, "players"), tiles, islands, fleets, armies };
}

const SQRT3 = Math.sqrt(3);

/** Centre d'une case pour un rayon de 1 : grille axiale puis plateau tourné de 60° (docs/board.md). */
export function unitPos(x: number, y: number): { x: number; y: number } {
  const px = SQRT3 * (x - y / 2);
  const py = 1.5 * y;
  return { x: px / 2 + (py * SQRT3) / 2, y: (-px * SQRT3) / 2 + py / 2 };
}

/** Sommets d'un hexagone « pointe en haut » de rayon 1 centré en (cx, cy). */
export function hexCorners(cx: number, cy: number): [number, number][] {
  return Array.from({ length: 6 }, (_, k) => {
    const a = (Math.PI / 180) * (60 * k - 90);
    return [cx + Math.cos(a), cy + Math.sin(a)];
  });
}

/** Couleurs des joueurs (1 violet, 2 jaune, 3 bleu, 4 rouge, 5 vert) ; 0 = neutre. */
export const PLAYER_COLORS: Record<number, string> = {
  0: "#c8c8c8",
  1: "#8a40c8",
  2: "#ecc828",
  3: "#3c6edc",
  4: "#d23737",
  5: "#1ec846",
};

export function playerColor(player: number): string {
  return PLAYER_COLORS[player] ?? PLAYER_COLORS[0]!;
}

const ISLAND_PALETTE = ["#c4aa70", "#a0b670", "#cc9468", "#8caa8c", "#bca08c", "#aa9660"];

export function islandColor(id: number): string {
  return ISLAND_PALETTE[((id % ISLAND_PALETTE.length) + ISLAND_PALETTE.length) % ISLAND_PALETTE.length]!;
}
