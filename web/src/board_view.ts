// Rendu SVG du plateau. La géométrie (`computeLayout`) est pure et testable sans DOM ;
// `renderBoard` en tire un élément <svg>. Visuels originaux (aplats et traits), sans asset.
import { type Board, type Tile, hexCorners, islandColor, playerColor, unitPos } from "./board";
import { buildingLetter, buildingName, creatureName } from "./names";
import type { GameView } from "./state";

export interface TileLayout {
  tile: Tile;
  cx: number;
  cy: number;
  corners: [number, number][];
}

export interface Layout {
  tiles: TileLayout[];
  /** Segments du contour de chaque île (arêtes qui ne touchent pas une autre case de la même île). */
  borders: Map<number, [number, number, number, number][]>;
  /** Centre de chaque île (moyenne de ses cases), pour son numéro et ses cornes. */
  islandCenters: Map<number, { x: number; y: number }>;
  viewBox: { x: number; y: number; w: number; h: number };
}

const key = (x: number, y: number): string => `${x.toFixed(3)},${y.toFixed(3)}`;

export function computeLayout(board: Board): Layout {
  const tiles: TileLayout[] = board.tiles.map((tile) => {
    const { x, y } = unitPos(tile.x, tile.y);
    return { tile, cx: x, cy: y, corners: hexCorners(x, y) };
  });
  const byCenter = new Map(tiles.map((t) => [key(t.cx, t.cy), t]));

  const borders = new Map<number, [number, number, number, number][]>();
  const sums = new Map<number, { x: number; y: number; n: number }>();
  for (const t of tiles) {
    if (!t.tile.land) continue;
    const id = t.tile.island;
    const s = sums.get(id) ?? { x: 0, y: 0, n: 0 };
    s.x += t.cx;
    s.y += t.cy;
    s.n += 1;
    sums.set(id, s);
    for (let k = 0; k < 6; k++) {
      const a = t.corners[k]!;
      const b = t.corners[(k + 1) % 6]!;
      // La case voisine de cette arête est le symétrique du centre par rapport au milieu de l'arête.
      const nx = a[0] + b[0] - t.cx;
      const ny = a[1] + b[1] - t.cy;
      const neighbor = byCenter.get(key(nx, ny));
      if (neighbor?.tile.land && neighbor.tile.island === id) continue;
      const list = borders.get(id) ?? [];
      list.push([a[0], a[1], b[0], b[1]]);
      borders.set(id, list);
    }
  }
  const islandCenters = new Map<number, { x: number; y: number }>();
  for (const [id, s] of sums) islandCenters.set(id, { x: s.x / s.n, y: s.y / s.n });

  const xs = tiles.flatMap((t) => t.corners.map((c) => c[0]));
  const ys = tiles.flatMap((t) => t.corners.map((c) => c[1]));
  const margin = 0.4;
  const minX = Math.min(...xs) - margin;
  const minY = Math.min(...ys) - margin;
  const viewBox = {
    x: minX,
    y: minY,
    w: Math.max(...xs) + margin - minX,
    h: Math.max(...ys) + margin - minY,
  };
  return { tiles, borders, islandCenters, viewBox };
}

const SVG_NS = "http://www.w3.org/2000/svg";

function el<K extends keyof SVGElementTagNameMap>(
  tag: K,
  attrs: Record<string, string | number>,
  parent?: Element,
): SVGElementTagNameMap[K] {
  const e = document.createElementNS(SVG_NS, tag);
  for (const [k, v] of Object.entries(attrs)) e.setAttribute(k, String(v));
  parent?.appendChild(e);
  return e;
}

export interface BoardHighlights {
  tiles: Set<string>; // cases de mer, "x,y"
  islands: Set<number>; // îles entières
  selectedTile: string | null;
  selectedIsland: number | null;
}

export interface BoardOptions {
  /** Cases et îles à mettre en évidence (cliquables). */
  highlights?: BoardHighlights;
  /** Montre le propriétaire de départ des îles (aperçu de la carte, hors partie). */
  showStartOwners?: boolean;
  /** État de la partie à dessiner (propriétaires, bâtiments, troupes, flottes, créatures). */
  view?: GameView;
  onTileClick?: (tile: Tile) => void;
}

const BUILDING_FILL: Record<string, string> = {
  port: "#3d7fb5",
  fortress: "#6f7480",
  temple: "#e6dcc0",
  university: "#8a5aa8",
  metropolis: "#e0b030",
};

export function renderBoard(board: Board, options: BoardOptions = {}): SVGSVGElement {
  const layout = computeLayout(board);
  const { viewBox: vb } = layout;
  const view = options.view;
  const svg = el("svg", {
    viewBox: `${vb.x} ${vb.y} ${vb.w} ${vb.h}`,
    class: "board",
    role: "img",
    "aria-label": `Plateau à ${board.players} joueurs`,
  });
  svg.style.width = "100%";
  svg.style.height = "100%";

  const owners = new Map<number, number>(
    view ? view.islandOwner : options.showStartOwners ? board.islands.map((i) => [i.id, i.owner] as [number, number]) : [],
  );

  const seaG = el("g", { class: "sea" }, svg);
  const landG = el("g", { class: "land" }, svg);
  for (const t of layout.tiles) {
    const points = t.corners.map((c) => `${c[0].toFixed(3)},${c[1].toFixed(3)}`).join(" ");
    const poly = el(
      "polygon",
      {
        points,
        fill: t.tile.land ? islandColor(t.tile.island) : "#2f6f9f",
        stroke: t.tile.land ? "#7a6a40" : "#235a85",
        "stroke-width": 0.04,
        "data-x": t.tile.x,
        "data-y": t.tile.y,
        ...(t.tile.land ? { "data-island": t.tile.island } : {}),
      },
      t.tile.land ? landG : seaG,
    );
    if (view && t.tile.land) {
      const owner = owners.get(t.tile.island) ?? 0;
      el("title", {}, poly).textContent = `Île ${t.tile.island}${owner > 0 ? ` (joueur ${owner})` : " (neutre)"}`;
    }
    if (options.onTileClick) {
      const handler = options.onTileClick;
      poly.addEventListener("click", () => handler(t.tile));
    }
  }

  if (options.highlights) drawHighlights(svg, layout, options.highlights);

  const bordersG = el("g", { class: "borders", fill: "none", "stroke-linecap": "round", "pointer-events": "none" }, svg);
  for (const [id, segs] of layout.borders) {
    const owner = owners.get(id) ?? 0;
    const g = el(
      "g",
      {
        stroke: owner > 0 ? playerColor(owner) : "#4a3e22",
        "stroke-width": owner > 0 ? 0.14 : 0.07,
        "data-island": id,
        "data-owner": owner,
      },
      bordersG,
    );
    for (const [x1, y1, x2, y2] of segs) el("line", { x1, y1, x2, y2 }, g);
  }

  const marksG = el("g", { class: "marks", "pointer-events": "none" }, svg);
  for (const t of layout.tiles) {
    if (t.tile.horn) hornMark(marksG, t.cx, t.cy);
  }
  const tilePos = new Map(layout.tiles.map((t) => [`${t.tile.x},${t.tile.y}`, t] as const));
  for (const isl of board.islands) {
    const c = layout.islandCenters.get(isl.id);
    if (!c) continue;
    if (!view) {
      const label = el("text", { x: c.x, y: c.y + 0.12, "text-anchor": "middle", "font-size": 0.38, fill: "#33290f" }, marksG);
      label.textContent = String(isl.id);
    }
    hornFan(marksG, c.x, c.y - 0.42, isl.horns + (view?.extraProsperity.get(isl.id) ?? 0));
  }

  if (view) drawGame(svg, board, view, tilePos);
  return svg;
}

function drawHighlights(svg: SVGSVGElement, layout: Layout, hl: BoardHighlights): void {
  const g = el("g", { class: "highlights", "pointer-events": "none" }, svg);
  for (const t of layout.tiles) {
    const key = `${t.tile.x},${t.tile.y}`;
    const selected = hl.selectedTile === key || (t.tile.land && hl.selectedIsland === t.tile.island);
    const lit = (t.tile.land ? hl.islands.has(t.tile.island) : hl.tiles.has(key)) || selected;
    if (!lit) continue;
    el(
      "polygon",
      {
        points: t.corners.map((c) => `${c[0].toFixed(3)},${c[1].toFixed(3)}`).join(" "),
        fill: selected ? "#ffd84d" : "#ffffff",
        "fill-opacity": selected ? 0.35 : 0.22,
        stroke: selected ? "#ffd84d" : "#ffffff",
        "stroke-width": selected ? 0.1 : 0.06,
        "stroke-dasharray": selected ? "" : "0.2 0.12",
        class: selected ? "hl selected" : "hl",
        "data-x": t.tile.x,
        "data-y": t.tile.y,
      },
      g,
    );
    svg.querySelector(`polygon[data-x="${t.tile.x}"][data-y="${t.tile.y}"]`)?.setAttribute("data-clickable", "true");
  }
}

type TilePos = Map<string, TileLayout>;

function drawGame(svg: SVGSVGElement, board: Board, view: GameView, tilePos: TilePos): void {
  const g = el("g", { class: "game", "pointer-events": "none" }, svg);

  // Bâtiments : l'emplacement i est sur la case i de l'île.
  const buildingsG = el("g", { class: "buildings" }, g);
  for (const isl of board.islands) {
    const slots = view.buildings.get(isl.id) ?? [];
    slots.forEach((b, i) => {
      const hex = isl.tiles[i];
      const t = hex && tilePos.get(`${hex[0]},${hex[1]}`);
      if (!b || !t) return;
      buildingBadge(buildingsG, t.cx, t.cy + 0.42, b);
    });
  }

  // Figurines des créatures (sur la dernière case de l'île, à droite).
  const figG = el("g", { class: "figurines" }, g);
  for (const f of view.figurines) {
    const isl = board.islands.find((i) => i.id === f.island);
    const hex = isl?.tiles[isl.tiles.length - 1];
    const t = hex && tilePos.get(`${hex[0]},${hex[1]}`);
    if (!t) continue;
    const grp = el("g", { class: "figurine", "data-creature": f.creature }, figG);
    el("title", {}, grp).textContent = `${creatureName(f.creature)} (joueur ${f.player})`;
    el("polygon", { points: `${t.cx + 0.4},${t.cy - 0.55} ${t.cx + 0.62},${t.cy - 0.15} ${t.cx + 0.18},${t.cy - 0.15}`, fill: playerColor(f.player), stroke: "#fff", "stroke-width": 0.05 }, grp);
    const txt = el("text", { x: t.cx + 0.4, y: t.cy - 0.2, "text-anchor": "middle", "font-size": 0.2, fill: "#111", "font-weight": "bold" }, grp);
    txt.textContent = creatureName(f.creature).charAt(0);
  }

  // Troupes : pastille dans la couleur du joueur, en haut à gauche de la première case de l'île.
  const troopsG = el("g", { class: "troops" }, g);
  for (const isl of board.islands) {
    const army = view.troops.get(isl.id);
    const hex = isl.tiles[0];
    const t = hex && tilePos.get(`${hex[0]},${hex[1]}`);
    if (!army || !t) continue;
    const grp = el("g", { class: "army", "data-island": isl.id, "data-player": army.player }, troopsG);
    el("title", {}, grp).textContent = `${army.count} troupe(s) du joueur ${army.player} sur l'île ${isl.id}`;
    helmet(grp, t.cx - 0.3, t.cy - 0.28, army.player, army.count);
  }

  // Flottes : coque et voile dans la couleur du joueur, effectif au centre.
  const fleetsG = el("g", { class: "fleets" }, g);
  for (const f of view.fleets) {
    const t = tilePos.get(`${f.x},${f.y}`);
    if (!t) continue;
    const grp = el("g", { class: "fleet", "data-x": f.x, "data-y": f.y, "data-player": f.player }, fleetsG);
    el("title", {}, grp).textContent = `${f.count} flotte(s) du joueur ${f.player}`;
    ship(grp, t.cx, t.cy, f.player, f.count);
  }

  if (view.kraken) {
    const t = tilePos.get(`${view.kraken[0]},${view.kraken[1]}`);
    if (t) {
      const grp = el("g", { class: "kraken" }, g);
      el("title", {}, grp).textContent = "Kraken : case interdite aux flottes";
      el("polygon", { points: t.corners.map((c) => c.join(",")).join(" "), fill: "#1a0f2e", "fill-opacity": 0.55, stroke: "#c03cff", "stroke-width": 0.08 }, grp);
      const txt = el("text", { x: t.cx, y: t.cy + 0.15, "text-anchor": "middle", "font-size": 0.5, fill: "#e6b3ff" }, grp);
      txt.textContent = "✕";
    }
  }

  if (view.battle) {
    let cx = 0;
    let cy = 0;
    let ok = false;
    if (view.battle.kind === "sea") {
      const w = view.battle.where as readonly [number, number];
      const t = tilePos.get(`${w[0]},${w[1]}`);
      if (t) [cx, cy, ok] = [t.cx, t.cy, true];
    } else {
      const isl = board.islands.find((i) => i.id === view.battle!.where);
      const hex = isl?.tiles[0];
      const t = hex && tilePos.get(`${hex[0]},${hex[1]}`);
      if (t) [cx, cy, ok] = [t.cx, t.cy, true];
    }
    if (ok) {
      const grp = el("g", { class: "battle" }, g);
      el("title", {}, grp).textContent = `Combat : joueur ${view.battle.attacker} (${view.battle.attackers}) contre joueur ${view.battle.defender}`;
      el("circle", { cx, cy, r: 0.95, fill: "none", stroke: "#ff3030", "stroke-width": 0.1, "stroke-dasharray": "0.25 0.15" }, grp);
    }
  }
}

function buildingBadge(parent: Element, x: number, y: number, kind: string): void {
  const big = kind === "metropolis";
  const w = big ? 0.62 : 0.5;
  const grp = el("g", { class: "building", "data-building": kind }, parent);
  el("title", {}, grp).textContent = buildingName(kind);
  el("rect", { x: x - w / 2, y: y - w / 2, width: w, height: w, rx: 0.08, fill: BUILDING_FILL[kind] ?? "#888", stroke: big ? "#7a5a00" : "#222", "stroke-width": big ? 0.07 : 0.04 }, grp);
  const txt = el("text", { x, y: y + 0.12, "text-anchor": "middle", "font-size": big ? 0.42 : 0.34, "font-weight": "bold", fill: kind === "temple" || kind === "metropolis" ? "#222" : "#fff" }, grp);
  txt.textContent = buildingLetter(kind);
}

function helmet(parent: Element, x: number, y: number, player: number, count: number): void {
  el("circle", { cx: x, cy: y, r: 0.3, fill: "#1c1814", stroke: playerColor(player), "stroke-width": 0.08 }, parent);
  // Casque : dôme et crête.
  el("path", { d: `M ${x - 0.15} ${y + 0.04} A 0.15 0.15 0 0 1 ${x + 0.15} ${y + 0.04} Z`, fill: "#c8c8c8" }, parent);
  el("rect", { x: x - 0.02, y: y - 0.2, width: 0.04, height: 0.1, fill: playerColor(player) }, parent);
  const badge = { x: x + 0.22, y: y + 0.22 };
  el("circle", { cx: badge.x, cy: badge.y, r: 0.17, fill: "#14100e" }, parent);
  const txt = el("text", { x: badge.x, y: badge.y + 0.07, "text-anchor": "middle", "font-size": 0.22, fill: "#fff", "font-weight": "bold" }, parent);
  txt.textContent = String(count);
}

function ship(parent: Element, x: number, y: number, player: number, count: number): void {
  const color = playerColor(player);
  el("polygon", { points: `${x - 0.38},${y + 0.02} ${x + 0.38},${y + 0.02} ${x + 0.24},${y + 0.3} ${x - 0.24},${y + 0.3}`, fill: color, stroke: "#fff", "stroke-width": 0.05 }, parent);
  el("polygon", { points: `${x},${y - 0.42} ${x + 0.3},${y - 0.02} ${x},${y - 0.02}`, fill: color, stroke: "#fff", "stroke-width": 0.04 }, parent);
  el("circle", { cx: x + 0.28, cy: y + 0.28, r: 0.17, fill: "#14100e" }, parent);
  const txt = el("text", { x: x + 0.28, y: y + 0.35, "text-anchor": "middle", "font-size": 0.22, fill: "#fff", "font-weight": "bold" }, parent);
  txt.textContent = String(count);
}

/** Cornes d'une île en éventail : trois au plus, la dernière porte le total au-delà. */
export function hornFan(parent: Element, cx: number, cy: number, count: number): void {
  const shown = Math.min(count, 3);
  for (let i = 0; i < shown; i++) hornMark(parent, cx + (i - (shown - 1) / 2) * 0.4, cy);
  if (count > 3) {
    const t = el("text", { x: cx + 0.4, y: cy + 0.08, "text-anchor": "middle", "font-size": 0.26, "font-weight": "bold", fill: "#3a2a00", class: "horn-total" }, parent);
    t.textContent = String(count);
  }
}

/** Corne d'abondance : un petit lingot doré. */
function hornMark(parent: Element, x: number, y: number): void {
  el("circle", { cx: x, cy: y, r: 0.2, fill: "#f0c040", stroke: "#8a6a10", "stroke-width": 0.04, class: "horn" }, parent);
}
