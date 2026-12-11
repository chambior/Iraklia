// Rendu SVG du plateau, sur le modèle du client C++ (client/src/board_view.cpp). La géométrie
// (`computeLayout`) est pure et testable sans DOM ; `renderBoard` en tire un élément <svg>.
// Avec les illustrations facultatives (art.ts) : mer et terre texturées, images d'îles, contours
// teintés, icônes ; sans elles, des formes simples.
import { type Art, NO_ART } from "./art";
import { type Board, type Tile, hexCorners, islandColor, playerColor, unitPos } from "./board";
import { type IslandFit, fitIsland, fitTransform } from "./island_fit";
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
  const margin = 1.0;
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
  /** Illustrations facultatives. */
  art?: Art;
  onTileClick?: (tile: Tile) => void;
  /** Survol d'une case (null : la souris quitte le plateau), pour l'infobulle. */
  onTileHover?: (tile: Tile | null, event: MouseEvent) => void;
}

const BUILDING_FILL: Record<string, string> = {
  port: "#3d7fb5",
  fortress: "#6f7480",
  temple: "#e6dcc0",
  university: "#8a5aa8",
  metropolis: "#e0b030",
};

const pointsOf = (corners: [number, number][]): string => corners.map((c) => `${c[0].toFixed(3)},${c[1].toFixed(3)}`).join(" ");

/** Fond d'un emblème : clair si la couleur du joueur est très sombre, sinon sombre (comme le C++). */
export function emblemBack(color: string): string {
  const n = parseInt(color.slice(1), 16);
  const lum = 0.299 * ((n >> 16) & 255) + 0.587 * ((n >> 8) & 255) + 0.114 * (n & 255);
  return lum < 70 ? "#e2dcd0" : "#1e1a18";
}

/** Une texture répétée, ancrée au plateau : une tuile couvre 6 rayons (comme le C++). */
function pattern(defs: Element, id: string, url: string, shade: number): void {
  const p = el("pattern", { id, patternUnits: "userSpaceOnUse", width: 6, height: 6 }, defs);
  el("image", { href: url, width: 6, height: 6, preserveAspectRatio: "none" }, p);
  if (shade > 0) el("rect", { width: 6, height: 6, fill: "#06142c", "fill-opacity": shade }, p);
}

/** Filtre qui multiplie une image claire par la couleur d'un joueur (voile, crête, contour). */
function tintFilter(defs: Element, id: string, color: string): void {
  const f = el("filter", { id, "color-interpolation-filters": "sRGB", x: 0, y: 0, width: 1, height: 1 }, defs);
  el("feFlood", { "flood-color": color, result: "c" }, f);
  el("feComposite", { in: "c", in2: "SourceGraphic", operator: "arithmetic", k1: 1, k2: 0, k3: 0, k4: 0 }, f);
}

export function renderBoard(board: Board, options: BoardOptions = {}): SVGSVGElement {
  const layout = computeLayout(board);
  const { viewBox: vb } = layout;
  const view = options.view;
  const art = options.art ?? NO_ART;
  const svg = el("svg", {
    viewBox: `${vb.x} ${vb.y} ${vb.w} ${vb.h}`,
    class: "board",
    role: "img",
    "aria-label": `Plateau à ${board.players} joueurs`,
  });
  svg.style.width = "100%";
  svg.style.height = "100%";
  if (options.onTileHover) {
    const hover = options.onTileHover;
    svg.addEventListener("mouseleave", (e) => hover(null, e));
  }
  const defs = el("defs", {}, svg);
  for (const p of [1, 2, 3, 4, 5]) tintFilter(defs, `tint-${p}`, playerColor(p));
  const seaUrl = art.url("terrain_sea");
  const landUrl = art.url("terrain_land");
  if (seaUrl) pattern(defs, "sea-tex", seaUrl, 0.25);
  if (landUrl) pattern(defs, "land-tex", landUrl, 0);

  const owners = new Map<number, number>(
    view ? view.islandOwner : options.showStartOwners ? board.islands.map((i) => [i.id, i.owner] as [number, number]) : [],
  );

  // Images d'îles entières : calculées une fois par île.
  const fits = new Map<number, IslandFit>();
  if (art.islands.length) {
    for (const isl of board.islands) {
      const f = fitIsland(isl.tiles.map(([x, y]) => unitPos(x, y)), art.islands.filter((s) => art.has(s.file)));
      if (f) fits.set(isl.id, f);
    }
  }

  const seaG = el("g", { class: "sea" }, svg);
  const spritesG = el("g", { class: "island-art", "pointer-events": "none" }, svg);
  const landG = el("g", { class: "land" }, svg);
  for (const t of layout.tiles) {
    const fitted = t.tile.land && fits.has(t.tile.island);
    const fill = !t.tile.land
      ? seaUrl
        ? "url(#sea-tex)"
        : "#2f6f9f"
      : fitted
        ? "#000"
        : landUrl
          ? "url(#land-tex)"
          : islandColor(t.tile.island);
    const poly = el(
      "polygon",
      {
        points: pointsOf(t.corners),
        fill,
        ...(fitted ? { "fill-opacity": 0 } : {}),
        stroke: t.tile.land ? (fitted || landUrl ? "none" : "#7a6a40") : seaUrl ? "#7fb6e0" : "#235a85",
        "stroke-width": 0.04,
        ...(seaUrl && !t.tile.land ? { "stroke-opacity": 0.35 } : {}),
        "data-x": t.tile.x,
        "data-y": t.tile.y,
        ...(t.tile.land ? { "data-island": t.tile.island } : {}),
      },
      t.tile.land ? landG : seaG,
    );
    if (t.tile.land && landUrl && !fitted) {
      // terre texturée, légèrement teintée par île pour les distinguer
      el("polygon", { points: pointsOf(t.corners), fill: islandColor(t.tile.island), "fill-opacity": 0.2, "pointer-events": "none" }, landG);
    }
    if (view && t.tile.land) {
      const owner = owners.get(t.tile.island) ?? 0;
      el("title", {}, poly).textContent = `Île ${t.tile.island}${owner > 0 ? ` (joueur ${owner})` : " (neutre)"}`;
    }
    if (options.onTileClick) {
      const handler = options.onTileClick;
      poly.addEventListener("click", () => handler(t.tile));
    }
    if (options.onTileHover) {
      const hover = options.onTileHover;
      poly.addEventListener("mousemove", (e) => hover(t.tile, e));
    }
  }

  for (const [id, f] of fits) {
    const owner = owners.get(id) ?? 0;
    const transform = fitTransform(f);
    const g = el("g", { transform, "data-island": id, class: "island-sprite" }, spritesG);
    const size = { width: f.sprite.width, height: f.sprite.height };
    el("image", { href: art.url(f.sprite.file)!, ...size }, g);
    if (owner > 0 && f.sprite.rim) {
      el("image", { href: art.url(`${f.sprite.file}_rim`)!, ...size, filter: `url(#tint-${owner})`, opacity: 0.88, class: "rim" }, g);
    } else if (owner === 0 && f.sprite.gray) {
      el("image", { href: art.url(`${f.sprite.file}_gray`)!, ...size, opacity: 0.59, class: "gray" }, g);
    }
  }

  if (options.highlights) drawHighlights(svg, layout, options.highlights);

  const bordersG = el("g", { class: "borders", fill: "none", "stroke-linecap": "round", "pointer-events": "none" }, svg);
  for (const [id, segs] of layout.borders) {
    const owner = owners.get(id) ?? 0;
    const fitted = fits.has(id);
    const g = el(
      "g",
      {
        stroke: owner > 0 ? playerColor(owner) : "#4a3e22",
        "stroke-width": fitted ? 0 : owner > 0 ? 0.14 : 0.07,
        "data-island": id,
        "data-owner": owner,
      },
      bordersG,
    );
    if (!fitted) for (const [x1, y1, x2, y2] of segs) el("line", { x1, y1, x2, y2 }, g);
  }

  const marksG = el("g", { class: "marks", "pointer-events": "none" }, svg);
  const ingot = art.url("icon_ingot");
  for (const t of layout.tiles) {
    if (t.tile.horn) hornMark(marksG, t.cx, t.cy, ingot);
  }
  const tilePos = new Map(layout.tiles.map((t) => [`${t.tile.x},${t.tile.y}`, t] as const));
  for (const isl of board.islands) {
    const c = layout.islandCenters.get(isl.id);
    if (!c) continue;
    if (!view) {
      const label = el("text", { x: c.x, y: c.y + 0.12, "text-anchor": "middle", "font-size": 0.38, fill: "#33290f" }, marksG);
      label.textContent = String(isl.id);
    }
    hornFan(marksG, c.x, c.y - 0.42, isl.horns + (view?.extraProsperity.get(isl.id) ?? 0), ingot);
  }

  if (view) drawGame(svg, board, view, tilePos, art);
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
        points: pointsOf(t.corners),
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

function drawGame(svg: SVGSVGElement, board: Board, view: GameView, tilePos: TilePos, art: Art): void {
  const g = el("g", { class: "game", "pointer-events": "none" }, svg);
  const at = (hex: readonly number[] | undefined) => (hex ? tilePos.get(`${hex[0]},${hex[1]}`) : undefined);

  // Bâtiments : l'emplacement i est sur la case i de l'île.
  const buildingsG = el("g", { class: "buildings" }, g);
  for (const isl of board.islands) {
    const slots = view.buildings.get(isl.id) ?? [];
    slots.forEach((b, i) => {
      const t = at(isl.tiles[i]);
      if (!b || !t) return;
      const url = art.url(`building_${b}`);
      if (url) {
        const side = b === "metropolis" ? 1.5 : 1.25;
        const grp = el("g", { class: "building", "data-building": b }, buildingsG);
        el("title", {}, grp).textContent = buildingName(b);
        el("image", { href: url, x: t.cx - side / 2, y: t.cy + 0.12 - side / 2, width: side, height: side }, grp);
      } else buildingBadge(buildingsG, t.cx, t.cy + 0.42, b);
    });
  }

  // Figurines des créatures (sur la dernière case de l'île, à droite).
  const figG = el("g", { class: "figurines" }, g);
  for (const f of view.figurines) {
    const isl = board.islands.find((i) => i.id === f.island);
    const t = at(isl?.tiles[isl.tiles.length - 1]);
    if (!t) continue;
    const grp = el("g", { class: "figurine", "data-creature": f.creature }, figG);
    el("title", {}, grp).textContent = `${creatureName(f.creature)} (joueur ${f.player})`;
    const url = art.url(f.creature);
    if (url) {
      el("circle", { cx: t.cx + 0.4, cy: t.cy - 0.35, r: 0.3, fill: emblemBack(playerColor(f.player)), stroke: playerColor(f.player), "stroke-width": 0.06 }, grp);
      el("image", { href: url, x: t.cx + 0.12, y: t.cy - 0.63, width: 0.56, height: 0.56, "clip-path": "circle(50%)", preserveAspectRatio: "xMidYMin slice" }, grp);
    } else {
      el("polygon", { points: `${t.cx + 0.4},${t.cy - 0.55} ${t.cx + 0.62},${t.cy - 0.15} ${t.cx + 0.18},${t.cy - 0.15}`, fill: playerColor(f.player), stroke: "#fff", "stroke-width": 0.05 }, grp);
      const txt = el("text", { x: t.cx + 0.4, y: t.cy - 0.2, "text-anchor": "middle", "font-size": 0.2, fill: "#111", "font-weight": "bold" }, grp);
      txt.textContent = creatureName(f.creature).charAt(0);
    }
  }

  // Troupes : dans un coin de la première case de l'île (la place reste pour les bâtiments).
  const troopsG = el("g", { class: "troops" }, g);
  for (const isl of board.islands) {
    const army = view.troops.get(isl.id);
    const t = at(isl.tiles[0]);
    if (!army || !t) continue;
    const grp = el("g", { class: "army", "data-island": isl.id, "data-player": army.player }, troopsG);
    el("title", {}, grp).textContent = `${army.count} troupe(s) du joueur ${army.player} sur l'île ${isl.id}`;
    if (art.has("icon_soldier_body")) emblem(grp, t.cx - 0.2, t.cy - 0.25, army.player, army.count, art, "icon_soldier_body", "icon_soldier_crest");
    else helmet(grp, t.cx - 0.3, t.cy - 0.28, army.player, army.count);
  }

  // Flottes : trirème (voile à la couleur du joueur) et effectif.
  const fleetsG = el("g", { class: "fleets" }, g);
  for (const f of view.fleets) {
    const t = tilePos.get(`${f.x},${f.y}`);
    if (!t) continue;
    const grp = el("g", { class: "fleet", "data-x": f.x, "data-y": f.y, "data-player": f.player }, fleetsG);
    el("title", {}, grp).textContent = `${f.count} flotte(s) du joueur ${f.player}`;
    if (art.has("icon_ship_body")) emblem(grp, t.cx, t.cy, f.player, f.count, art, "icon_ship_body", "icon_ship_sail");
    else ship(grp, t.cx, t.cy, f.player, f.count);
  }

  if (view.kraken) {
    const t = at(view.kraken);
    if (t) {
      const grp = el("g", { class: "kraken" }, g);
      el("title", {}, grp).textContent = "Kraken : case interdite aux flottes";
      el("polygon", { points: pointsOf(t.corners), fill: "#6e1e3c", "fill-opacity": 0.85, stroke: "#c84678", "stroke-width": 0.08 }, grp);
      const txt = el("text", { x: t.cx, y: t.cy + 0.17, "text-anchor": "middle", "font-size": 0.5, fill: "#f0c8d8" }, grp);
      txt.textContent = "K";
    }
  }

  if (view.battle) {
    let t: TileLayout | undefined;
    if (view.battle.kind === "sea") t = at(view.battle.where as readonly number[]);
    else t = at(board.islands.find((i) => i.id === view.battle!.where)?.tiles[0]);
    if (t) {
      const grp = el("g", { class: "battle" }, g);
      el("title", {}, grp).textContent = `Combat : joueur ${view.battle.attacker} (${view.battle.attackers}) contre joueur ${view.battle.defender}`;
      el("circle", { cx: t.cx, cy: t.cy, r: 0.95, fill: "none", stroke: "#ff3030", "stroke-width": 0.1, "stroke-dasharray": "0.25 0.15" }, grp);
    }
  }
}

/** Pion illustré : rond de la couleur du joueur, image grise, calque teinté, pastille d'effectif. */
function emblem(parent: Element, x: number, y: number, player: number, count: number, art: Art, body: string, tint: string): void {
  const color = playerColor(player);
  el("circle", { cx: x, cy: y, r: 0.36, fill: emblemBack(color), stroke: color, "stroke-width": 0.07 }, parent);
  el("image", { href: art.url(body)!, x: x - 0.375, y: y - 0.375, width: 0.75, height: 0.75 }, parent);
  const tintUrl = art.url(tint);
  if (tintUrl) el("image", { href: tintUrl, x: x - 0.375, y: y - 0.375, width: 0.75, height: 0.75, filter: `url(#tint-${player})` }, parent);
  countBadge(parent, x + 0.3, y + 0.3, count);
}

function countBadge(parent: Element, x: number, y: number, count: number): void {
  el("circle", { cx: x, cy: y, r: 0.17, fill: "#14100e", stroke: "#fff", "stroke-width": 0.03 }, parent);
  const txt = el("text", { x, y: y + 0.075, "text-anchor": "middle", "font-size": 0.22, fill: "#fff", "font-weight": "bold" }, parent);
  txt.textContent = String(count);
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
  el("path", { d: `M ${x - 0.15} ${y + 0.04} A 0.15 0.15 0 0 1 ${x + 0.15} ${y + 0.04} Z`, fill: "#c8c8c8" }, parent);
  el("rect", { x: x - 0.02, y: y - 0.2, width: 0.04, height: 0.1, fill: playerColor(player) }, parent);
  countBadge(parent, x + 0.22, y + 0.22, count);
}

function ship(parent: Element, x: number, y: number, player: number, count: number): void {
  const color = playerColor(player);
  el("polygon", { points: `${x - 0.38},${y + 0.02} ${x + 0.38},${y + 0.02} ${x + 0.24},${y + 0.3} ${x - 0.24},${y + 0.3}`, fill: color, stroke: "#fff", "stroke-width": 0.05 }, parent);
  el("polygon", { points: `${x},${y - 0.42} ${x + 0.3},${y - 0.02} ${x},${y - 0.02}`, fill: color, stroke: "#fff", "stroke-width": 0.04 }, parent);
  countBadge(parent, x + 0.28, y + 0.28, count);
}

/** Cornes d'une île en éventail : trois au plus, la dernière porte le total au-delà. */
export function hornFan(parent: Element, cx: number, cy: number, count: number, ingot: string | null = null): void {
  const shown = Math.min(count, 3);
  for (let i = 0; i < shown; i++) hornMark(parent, cx + (i - (shown - 1) / 2) * 0.4, cy, ingot);
  if (count > 3) {
    const t = el("text", { x: cx + 0.4, y: cy + 0.08, "text-anchor": "middle", "font-size": 0.26, "font-weight": "bold", fill: "#3a2a00", class: "horn-total" }, parent);
    t.textContent = String(count);
  }
}

/** Corne d'abondance : lingot illustré, ou pastille dorée. */
function hornMark(parent: Element, x: number, y: number, ingot: string | null): void {
  if (ingot) el("image", { href: ingot, x: x - 0.28, y: y - 0.28, width: 0.56, height: 0.56, class: "horn" }, parent);
  else el("circle", { cx: x, cy: y, r: 0.2, fill: "#f0c040", stroke: "#8a6a10", "stroke-width": 0.04, class: "horn" }, parent);
}
