"""Génère les cartes 2, 3 et 4 joueurs (JSON version 1) à partir de dessins déclaratifs.

Usage : py tools/make_maps.py [dossier de sortie]   (défaut : server/src/iraklia/maps)

Ces plateaux reproduisent les schémas de mise en place du livret de règles (p. 7-8, voir docs/board.md) :
formes des îles, flottes et armées de départ relevées case par case sur les schémas ; seules les cornes
d'abondance des îles, illisibles sous les pions, suivent la règle ci-dessous. Vérifié ici :
  * chaque joueur démarre avec 2 îles, 2 flottes et 2 armées (une par île), et 2 PO de revenu
    (cornes de ses îles + corne en mer sous ses flottes) ;
  * des îles de 1 case valent 2 cornes, de 2 cases 1 corne, de 3 cases ou plus aucune ;
  * deux îles ne se touchent jamais, la mer est d'un seul tenant ;
  * chaque flotte de départ est en mer, voisine d'une île de son propriétaire.
"""

from __future__ import annotations

import json
import sys
from pathlib import Path
from typing import Any

Cell = tuple[int, int]
NEIGHBORS = ((1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (-1, -1))


def build(
    players: int,
    cells: set[Cell],
    islands: list[tuple[list[Cell], int]],  # (cases, propriétaire — 0 si neutre)
    sea_horns: set[Cell],
    fleets: list[tuple[int, Cell]],
) -> dict[str, Any]:
    owner_of: dict[int, int] = {}
    land: dict[Cell, int] = {}
    out_islands = []
    for i, (tiles, owner) in enumerate(islands, start=1):
        for c in tiles:
            assert c in cells, f"île {i} hors plateau : {c}"
            assert c not in land, f"case partagée : {c}"
            land[c] = i
        horns = {1: 2, 2: 1}.get(len(tiles), 0)
        owner_of[i] = owner
        out_islands.append({"id": i, "tiles": [list(c) for c in sorted(tiles)], "horns": horns, "owner": owner})
    for c, i in land.items():  # deux îles ne se touchent pas
        for dx, dy in NEIGHBORS:
            j = land.get((c[0] + dx, c[1] + dy))
            assert j in (None, i), f"îles {i} et {j} se touchent en {c}"
    tiles_out: list[dict[str, Any]] = []
    for c in sorted(cells):
        if c in land:
            tiles_out.append({"x": c[0], "y": c[1], "kind": "land", "island": land[c]})
        else:
            tiles_out.append({"x": c[0], "y": c[1], "kind": "sea", "horn": c in sea_horns})
    for c in sea_horns:
        assert c in cells and c not in land, f"corne en mer invalide : {c}"
    for p in range(1, players + 1):
        mine = [i for i, o in owner_of.items() if o == p]
        assert len(mine) == 2, f"joueur {p} : {len(mine)} îles"
        own_fleets = [c for q, c in fleets if q == p]
        income = sum(isl["horns"] for isl in out_islands if isl["owner"] == p) + sum(c in sea_horns for c in own_fleets)
        assert income == 2, f"revenu du joueur {p} : {income} PO"
        assert len(own_fleets) == 2, f"joueur {p} : {len(own_fleets)} flottes"
        for c in own_fleets:
            assert c in cells and c not in land, f"flotte hors mer : {c}"
            near = {land.get((c[0] + dx, c[1] + dy)) for dx, dy in NEIGHBORS}
            assert near & set(mine), f"flotte {c} du joueur {p} loin de ses îles"
    sea = cells - set(land)
    seen = {next(iter(sea))}
    todo = list(seen)
    while todo:
        x, y = todo.pop()
        for dx, dy in NEIGHBORS:
            n = (x + dx, y + dy)
            if n in sea and n not in seen:
                seen.add(n)
                todo.append(n)
    assert seen == sea, "mer non connexe"
    return {
        "version": 1,
        "players": players,
        "tiles": tiles_out,
        "islands": out_islands,
        "fleets": [{"player": p, "x": c[0], "y": c[1]} for p, c in sorted(fleets)],
        "armies": [{"player": o, "island": i} for i, o in owner_of.items() if o],
    }


def tile(row: int, col: int, a: int, b: int) -> Cell:
    """Case lue sur le schéma du livret (ligne, colonne de la grille en quinconce) -> coordonnées d'Iraklia.

    Les schémas (livret p. 7-8) sont une grille de cercles, lignes impaires décalées vers la droite ;
    x = q + a, y = q + ligne + b avec q = colonne - ligne // 2 (axiale). (a, b) place l'origine.
    """
    q = col - (row - (row & 1)) // 2
    return q + a, q + row + b


def almond_cells() -> set[Cell]:
    """Plateau à 2 et 3 joueurs : 47 cases (11 lignes de 2 à 7 cases), carré 7x7 sans deux coins."""
    return {(x, y) for x in range(7) for y in range(7) if abs(x - y) <= 5}


def hexagon_4p() -> set[Cell]:
    """Plateau à 4 joueurs : hexagone irrégulier de 69 cases (côtés de 4 et 6 cases), 11 lignes."""
    rows = {-8: (-3, 0), -7: (-4, 0), -6: (-4, 1), -5: (-5, 1), -4: (-5, 2), -3: (-6, 2),
            -2: (-5, 2), -1: (-5, 1), 0: (-4, 1), 1: (-4, 0), 2: (-3, 0)}
    return {tile(r, c, 4, 7) for r, (lo, hi) in rows.items() for c in range(lo, hi + 1)}


# Cases d'angle : le livret y dessine une flèche, c'est la corne de commerce maritime (cases « h » des anciens .pcm).
CORNERS_4P = {(0, 0), (0, 5), (3, 8), (5, 0), (8, 3), (8, 8)}
CORNERS_ALMOND = {(0, 0), (1, 6), (6, 1), (6, 6)}


# --- 4 joueurs (livret p. 7) --------------------------------------------------------------------
def four() -> dict[str, Any]:
    islands = {
        4: [[(-7, -4), (-7, -3), (-6, -4), (-6, -3)], [(-2, 0)]],  # rouge
        1: [[(-6, 0), (-6, 1)], [(-2, -5), (-1, -5), (-1, -4)]],  # noir
        2: [[(-5, -2), (-4, -1)], [(0, -2), (1, -3), (1, -2)]],  # jaune
        3: [[(-4, -4)], [(-2, 2), (-1, 1), (0, 1), (1, 0)]],  # bleu
        0: [[(-3, -3), (-2, -2)], [(-4, 1)]],  # neutres
    }
    ships = [(4, -7, -2), (4, -3, 0), (1, -5, 0), (1, -3, -6), (2, -3, -2), (2, 2, -3), (3, -3, -4), (3, 0, 0)]
    return from_schema(4, hexagon_4p(), CORNERS_4P, 4, 7, islands, ships)


# --- 3 et 2 joueurs (livret p. 8) ---------------------------------------------------------------
def three() -> dict[str, Any]:
    islands = {
        2: [[(-4, 2)], [(1, 5), (2, 5), (3, 4), (4, 4)]],  # jaune
        1: [[(-3, 3), (-3, 4)], [(0, 1), (1, 0), (1, 1)]],  # noir
        3: [[(-2, 2), (-1, 2)], [(3, 1), (4, 2), (5, 2)]],  # bleu
        0: [[(-1, 4)], [(1, 3)]],
    }
    ships = [(2, -3, 2), (2, 1, 4), (1, -2, 4), (1, 0, 0), (3, 0, 3), (3, 5, 3)]
    return from_schema(3, almond_cells(), CORNERS_ALMOND, 0, 0, islands, ships)


def two() -> dict[str, Any]:
    islands = {
        2: [[(-8, -2)], [(-3, 1), (-2, 1), (-1, 0), (0, 0)]],  # jaune
        1: [[(-7, -1), (-7, 0)], [(-1, -3), (0, -2), (1, -2)]],  # noir
        0: [[(-6, -2), (-5, -2)], [(-5, 0)], [(-4, -3), (-3, -4), (-3, -3)], [(-3, -1)]],
    }
    ships = [(2, -8, -1), (2, -4, 1), (1, -6, 0), (1, 1, -1)]
    return from_schema(2, almond_cells(), CORNERS_ALMOND, 2, 6, islands, ships)


def from_schema(players: int, cells: set[Cell], corners: set[Cell], a: int, b: int,
                islands: dict[int, list[list[tuple[int, int]]]], ships: list[tuple[int, int, int]]) -> dict[str, Any]:
    isl = []
    for owner, groups in islands.items():
        for g in groups:
            isl.append(([tile(r, c, a, b) for r, c in g], owner))
    fleets = [(p, tile(r, c, a, b)) for p, r, c in ships]
    return build(players, cells, isl, corners, fleets)


def main(dst: str) -> None:
    out = Path(dst)
    for players, board in ((2, two()), (3, three()), (4, four())):
        path = out / f"{players}p.json"
        path.write_text(dump(board), encoding="utf-8", newline="\n")
        print(path, len(board["tiles"]), "cases,", len(board["islands"]), "îles")


def dump(board: dict[str, Any]) -> str:
    parts = []
    for key, value in board.items():
        if isinstance(value, list):
            body = ",\n".join("    " + json.dumps(v, separators=(",", ":")) for v in value)
            parts.append(f'  "{key}": [\n{body}\n  ]')
        else:
            parts.append(f'  "{key}": {json.dumps(value)}')
    return "{\n" + ",\n".join(parts) + "\n}\n"


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "server/src/iraklia/maps")
