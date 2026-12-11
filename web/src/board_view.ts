// Rendu SVG du plateau. La géométrie (`computeLayout`) est pure et testable sans DOM ;
// `renderBoard` en tire un élément <svg>. Visuels originaux (aplats et traits), sans asset.
import { type Board, type Tile, hexCorners, islandColor, playerColor, unitPos } from "./board";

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

export interface BoardOptions {
  /** Montre le propriétaire de départ des îles (aperçu de la carte, hors partie). */
  showStartOwners?: boolean;
  onTileClick?: (tile: Tile) => void;
}

export function renderBoard(board: Board, options: BoardOptions = {}): SVGSVGElement {
  const layout = computeLayout(board);
  const { viewBox: vb } = layout;
  const svg = el("svg", {
    viewBox: `${vb.x} ${vb.y} ${vb.w} ${vb.h}`,
    class: "board",
    role: "img",
    "aria-label": `Plateau à ${board.players} joueurs`,
  });
  svg.style.width = "100%";
  svg.style.height = "100%";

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
    if (options.onTileClick) {
      const handler = options.onTileClick;
      poly.addEventListener("click", () => handler(t.tile));
    }
  }

  const ownerOf = new Map(board.islands.map((i) => [i.id, i.owner]));
  const bordersG = el("g", { class: "borders", fill: "none", "stroke-linecap": "round" }, svg);
  for (const [id, segs] of layout.borders) {
    const owner = options.showStartOwners ? (ownerOf.get(id) ?? 0) : 0;
    const g = el(
      "g",
      {
        stroke: owner > 0 ? playerColor(owner) : "#4a3e22",
        "stroke-width": owner > 0 ? 0.14 : 0.07,
        "data-island": id,
      },
      bordersG,
    );
    for (const [x1, y1, x2, y2] of segs) el("line", { x1, y1, x2, y2 }, g);
  }

  const marksG = el("g", { class: "marks", "pointer-events": "none" }, svg);
  for (const t of layout.tiles) {
    if (t.tile.horn) hornMark(marksG, t.cx, t.cy);
  }
  for (const isl of board.islands) {
    const c = layout.islandCenters.get(isl.id);
    if (!c) continue;
    const label = el("text", { x: c.x, y: c.y + 0.12, "text-anchor": "middle", "font-size": 0.38, fill: "#33290f" }, marksG);
    label.textContent = String(isl.id);
    for (let i = 0; i < isl.horns; i++) hornMark(marksG, c.x + (i - (isl.horns - 1) / 2) * 0.4, c.y - 0.42);
  }
  return svg;
}

/** Corne d'abondance : un petit lingot doré. */
function hornMark(parent: Element, x: number, y: number): void {
  el("circle", { cx: x, cy: y, r: 0.2, fill: "#f0c040", stroke: "#8a6a10", "stroke-width": 0.04, class: "horn" }, parent);
}
