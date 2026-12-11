import { describe, expect, it } from "vitest";
import { BoardError, hexCorners, islandColor, parseBoard, playerColor, unitPos } from "../src/board";
import { computeLayout, renderBoard } from "../src/board_view";
import { mapJson } from "./helpers";

describe("parseBoard", () => {
  it.each([
    [2, 47, 8],
    [3, 47, 8],
    [4, 69, 10],
    [5, 91, 13],
  ])("lit la carte à %i joueurs (%i cases, %i îles)", (players, tiles, islands) => {
    const board = parseBoard(mapJson(players));
    expect(board.players).toBe(players);
    expect(board.tiles).toHaveLength(tiles);
    expect(board.islands).toHaveLength(islands);
    const landTiles = board.tiles.filter((t) => t.land);
    expect(landTiles.length).toBe(board.islands.reduce((n, i) => n + i.tiles.length, 0));
  });

  it("refuse une carte mal formée", () => {
    expect(() => parseBoard(null)).toThrow(BoardError);
    expect(() => parseBoard({ version: 2 })).toThrow(BoardError);
    const bad = mapJson(5) as { tiles: unknown[] };
    expect(() => parseBoard({ ...bad, tiles: [{ x: 0, y: 0, kind: "lava" }] })).toThrow(BoardError);
    expect(() => parseBoard({ ...bad, tiles: [{ x: 0, y: 0, kind: "land" }] })).toThrow(BoardError);
  });
});

describe("géométrie", () => {
  it("place l'origine à l'origine et tourne le plateau de 60° anti-horaire", () => {
    expect(unitPos(0, 0)).toEqual({ x: 0, y: 0 });
    // (1, 0) : px = √3, py = 0 -> px' = √3/2, py' = -3/2 (vers le haut de l'écran)
    const p = unitPos(1, 0);
    expect(p.x).toBeCloseTo(Math.sqrt(3) / 2);
    expect(p.y).toBeCloseTo(-1.5);
  });

  it("deux cases voisines sont à √3 l'une de l'autre", () => {
    for (const [dx, dy] of [[1, 0], [-1, 0], [0, 1], [0, -1], [1, 1], [-1, -1]] as const) {
      const a = unitPos(2, 3);
      const b = unitPos(2 + dx, 3 + dy);
      expect(Math.hypot(a.x - b.x, a.y - b.y)).toBeCloseTo(Math.sqrt(3));
    }
  });

  it("hexCorners donne six sommets à distance 1 du centre", () => {
    const c = hexCorners(2, 3);
    expect(c).toHaveLength(6);
    for (const [x, y] of c) expect(Math.hypot(x - 2, y - 3)).toBeCloseTo(1);
  });

  it("couleurs : un joueur par couleur, neutre par défaut", () => {
    const couleurs = new Set([1, 2, 3, 4, 5].map(playerColor));
    expect(couleurs.size).toBe(5);
    expect(playerColor(9)).toBe(playerColor(0));
    expect(islandColor(-1)).toMatch(/^#/);
  });
});

describe("computeLayout", () => {
  it("contour d'une île d'une case : six arêtes ; île de trois cases : moins que 18", () => {
    const board = parseBoard(mapJson(5));
    const layout = computeLayout(board);
    for (const isl of board.islands) {
      const segs = layout.borders.get(isl.id)!;
      expect(segs.length).toBeLessThanOrEqual(6 * isl.tiles.length - 2 * (isl.tiles.length - 1));
      if (isl.tiles.length === 1) expect(segs).toHaveLength(6);
      expect(layout.islandCenters.has(isl.id)).toBe(true);
    }
  });

  it("le cadre englobe toutes les cases", () => {
    const layout = computeLayout(parseBoard(mapJson(4)));
    const { x, y, w, h } = layout.viewBox;
    for (const t of layout.tiles) {
      for (const [cx, cy] of t.corners) {
        expect(cx).toBeGreaterThanOrEqual(x);
        expect(cx).toBeLessThanOrEqual(x + w);
        expect(cy).toBeGreaterThanOrEqual(y);
        expect(cy).toBeLessThanOrEqual(y + h);
      }
    }
  });
});

describe("renderBoard", () => {
  it("dessine une case par hexagone, les cornes en mer et les numéros d'îles", () => {
    const board = parseBoard(mapJson(5));
    const svg = renderBoard(board, { showStartOwners: true });
    expect(svg.querySelectorAll("polygon")).toHaveLength(91);
    expect(svg.querySelectorAll(".sea polygon").length).toBe(board.tiles.filter((t) => !t.land).length);
    const seaHorns = board.tiles.filter((t) => t.horn).length;
    const islandHorns = board.islands.reduce((n, i) => n + i.horns, 0);
    expect(svg.querySelectorAll("circle.horn")).toHaveLength(seaHorns + islandHorns);
    expect(svg.querySelectorAll("text")).toHaveLength(board.islands.length);
  });

  it("remonte le clic sur une case", () => {
    const board = parseBoard(mapJson(3));
    const clicked: [number, number][] = [];
    const svg = renderBoard(board, { onTileClick: (t) => clicked.push([t.x, t.y]) });
    svg.querySelector("polygon")!.dispatchEvent(new Event("click"));
    expect(clicked).toHaveLength(1);
  });
});
