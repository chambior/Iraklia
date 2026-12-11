import { describe, expect, it } from "vitest";
import { Art, type IslandSprite } from "../src/art";
import { parseBoard, unitPos } from "../src/board";
import { renderBoard } from "../src/board_view";
import { fitIsland, fitTransform } from "../src/island_fit";
import { parseState } from "../src/state";
import { demoState, mapJson } from "./helpers";

const sprite = (file: string, tiles: [number, number][]): IslandSprite => ({ file, tiles, origin: [113.3, 124], radius: 80, rim: true, gray: true, width: 227, height: 248 });
const S3 = Math.sqrt(3);
// trois cases en ligne droite et trois en coude (mêmes formes que islands.json du client C++)
const LINE = sprite("islands/n3_line", [[0, 0], [S3 / 2, 1.5], [S3, 3]]);
const BENT = sprite("islands/n3_bent", [[0, 0], [S3 / 2, 1.5], [S3 * 1.5, 1.5]]);

const rot = (p: [number, number], deg: number, dx = 0, dy = 0) => {
  const a = (deg * Math.PI) / 180;
  return { x: p[0] * Math.cos(a) - p[1] * Math.sin(a) + dx, y: p[0] * Math.sin(a) + p[1] * Math.cos(a) + dy };
};

describe("fitIsland", () => {
  it("l'image telle quelle d'abord, posée sur la case qui correspond à sa case 0", () => {
    const island = LINE.tiles.map((p) => rot(p, 0, 5, -2));
    const f = fitIsland(island, [LINE, BENT])!;
    expect(f.sprite.file).toBe("islands/n3_line");
    expect(f.angle).toBe(0);
    expect(f.mirror).toBe(false);
    expect(f.anchor).toEqual({ x: 5, y: -2 });
  });

  it("trouve la rotation par pas de 60°", () => {
    const island = BENT.tiles.map((p) => rot(p, 120, 1, 1));
    const f = fitIsland(island, [LINE, BENT])!;
    expect(f.sprite.file).toBe("islands/n3_bent");
    expect(f.angle).toBe(120);
  });

  it("forme retournée : le placement trouvé (rotation, miroir éventuel) superpose bien toutes les cases", () => {
    // forme chirale de quatre cases : son miroir n'est pas une rotation d'elle-même
    const CHIRAL = sprite("islands/n4", [[0, 0], [S3 / 2, 1.5], [S3 * 1.5, 1.5], [S3 * 2, 3]]);
    const island = CHIRAL.tiles.map(([x, y]) => ({ x: -x, y }));
    const f = fitIsland(island, [CHIRAL])!;
    expect(f.mirror).toBe(true);
    const a = (f.angle * Math.PI) / 180;
    const placed = f.sprite.tiles.map(([x0, y]) => {
      const x = f.mirror ? -x0 : x0;
      return { x: x * Math.cos(a) - y * Math.sin(a) + f.anchor.x, y: x * Math.sin(a) + y * Math.cos(a) + f.anchor.y };
    });
    for (const p of placed) expect(island.some((u) => Math.hypot(u.x - p.x, u.y - p.y) < 0.01)).toBe(true);
  });

  it("aucune image de la bonne taille : rien", () => {
    expect(fitIsland([{ x: 0, y: 0 }], [LINE])).toBeNull();
  });

  it("transformation SVG : case 0 de l'image sur l'ancre, à l'échelle d'un rayon", () => {
    expect(fitTransform({ sprite: LINE, anchor: { x: 2, y: 3 }, angle: 60, mirror: true })).toBe("translate(2 3) rotate(60) scale(-0.0125 0.0125) translate(-113.3 -124)");
  });

  it("les cases d'une île du plateau (unitPos) se retrouvent si l'image a la même forme", () => {
    const board = parseBoard(mapJson(5));
    const isl = board.islands.find((i) => i.tiles.length === 3)!;
    const pts = isl.tiles.map(([x, y]) => unitPos(x, y));
    const shape = sprite("islands/x", pts.map((p) => [p.x - pts[0]!.x, p.y - pts[0]!.y] as [number, number]));
    expect(fitIsland(pts, [shape])).not.toBeNull();
  });
});

describe("plateau illustré", () => {
  it("images d'îles, contour teinté du propriétaire, voile gris des îles neutres, textures et icônes", () => {
    const board = parseBoard(mapJson(5));
    const shapes = board.islands.map((isl, n) => {
      const pts = isl.tiles.map(([x, y]) => unitPos(x, y));
      return sprite(`islands/s${n}`, pts.map((p) => [p.x - pts[0]!.x, p.y - pts[0]!.y] as [number, number]));
    });
    const files = ["terrain_sea", "terrain_land", "icon_ingot", "icon_ship_body", "icon_ship_sail", "icon_soldier_body", "icon_soldier_crest", "building_temple", ...shapes.flatMap((s) => [s.file, `${s.file}_rim`, `${s.file}_gray`])];
    const art = new Art({ files, islands: shapes }, "art/");
    const view = parseState(demoState());
    const svg = renderBoard(board, { view, art });
    expect(svg.querySelectorAll(".island-sprite")).toHaveLength(board.islands.length);
    const neutral = [...view.islandOwner].filter(([, o]) => o === 0).length;
    expect(svg.querySelectorAll(".island-sprite image.gray")).toHaveLength(neutral);
    expect(svg.querySelectorAll(".island-sprite image.rim")).toHaveLength(board.islands.length - neutral);
    expect(svg.querySelector('.island-sprite[data-island="4"] image.rim')!.getAttribute("filter")).toBe("url(#tint-4)");
    expect(svg.querySelector('.sea polygon')!.getAttribute("fill")).toBe("url(#sea-tex)");
    expect(svg.querySelectorAll("image.horn").length).toBeGreaterThan(0);
    expect(svg.querySelectorAll('g.fleet image[filter="url(#tint-2)"]').length).toBeGreaterThan(0);
    expect(svg.querySelectorAll('g.building[data-building="temple"] image').length).toBeGreaterThan(0);
    expect(svg.querySelectorAll('g.building[data-building="port"] rect').length).toBeGreaterThan(0); // image absente : repli
    // les cases d'îles illustrées restent cliquables (transparentes)
    expect(svg.querySelector('.land polygon[data-island="1"]')!.getAttribute("fill-opacity")).toBe("0");
  });
});
