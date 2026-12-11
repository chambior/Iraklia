// Placement des images d'îles entières : portage de `fit_island` (client/src/board_view.cpp).
// Une image décrit ses cases (en rayons, relatives à sa case 0) ; on cherche une rotation par pas de
// 60° et un éventuel miroir qui la superposent aux cases d'une île du plateau.
import type { IslandSprite } from "./art";

export interface IslandFit {
  sprite: IslandSprite;
  anchor: { x: number; y: number }; // centre de la case du plateau où se pose la case 0 de l'image
  angle: number; // degrés, sens horaire à l'écran
  mirror: boolean;
}

type P = { x: number; y: number };

/** `island` : centres des cases de l'île, en rayons (comme `unitPos`). */
export function fitIsland(island: P[], sprites: IslandSprite[]): IslandFit | null {
  // D'abord l'image telle quelle (lumière et sens de la texture d'origine), ensuite tournée ou retournée.
  for (let pass = 0; pass < 2; pass++) {
    for (const sprite of sprites) {
      if (sprite.tiles.length !== island.length) continue;
      for (let mirror = 0; mirror < 2; mirror++) {
        for (let k = 0; k < 6; k++) {
          if ((pass === 0) !== (mirror === 0 && k === 0)) continue;
          const a = (k * Math.PI) / 3;
          const ca = Math.cos(a);
          const sa = Math.sin(a);
          const t = sprite.tiles.map(([x0, y]) => {
            const x = mirror ? -x0 : x0;
            return { x: x * ca - y * sa, y: x * sa + y * ca };
          });
          for (const u0 of island) {
            const ok = t.every((ti) => island.some((u) => (u.x - (u0.x + ti.x)) ** 2 + (u.y - (u0.y + ti.y)) ** 2 < 0.01));
            if (ok) return { sprite, anchor: u0, angle: k * 60, mirror: mirror === 1 };
          }
        }
      }
    }
  }
  return null;
}

/** Transformation SVG qui pose l'image (pixels) sur le plateau (rayons). */
export function fitTransform(f: IslandFit): string {
  const k = 1 / f.sprite.radius;
  const [ox, oy] = f.sprite.origin;
  return `translate(${f.anchor.x} ${f.anchor.y}) rotate(${f.angle}) scale(${f.mirror ? -k : k} ${k}) translate(${-ox} ${-oy})`;
}
