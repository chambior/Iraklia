"""Génère les cartes 2, 3 et 4 joueurs (JSON version 1) à partir de dessins déclaratifs.

Usage : py tools/make_maps.py [dossier de sortie]   (défaut : server/src/iraklia/maps)

Les cartes 3 et 4 joueurs de l'ancien format .pcm étaient irrécupérables ; ces plateaux sont des
mises en place originales d'Iraklia, inspirées des schémas du livret (voir docs/board.md).
Règles de conception, vérifiées ici :
  * chaque joueur démarre avec 2 îles, 2 flottes et 2 armées (une par île), et 2 PO de revenu ;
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


def mirror(cells: list[Cell], size: int) -> list[Cell]:
    return [(size - x, size - y) for x, y in cells]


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
        assert sum(isl["horns"] for isl in out_islands if isl["owner"] == p) == 2, f"revenu du joueur {p}"
        own_fleets = [c for q, c in fleets if q == p]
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


def hexagon(r: int) -> set[Cell]:
    return {(x, y) for x in range(2 * r + 1) for y in range(2 * r + 1) if abs(x - y) <= r}


def strip() -> set[Cell]:
    """Plateau en « amande » des parties à 2 et 3 joueurs."""
    return {c for c in hexagon(4) if abs(c[0] - c[1]) <= 3}


# --- 4 joueurs : hexagone de rayon 4, symétrie centrale (joueur 1 <-> 3, 2 <-> 4) ----------------
def four() -> dict[str, Any]:
    half: list[tuple[list[Cell], int]] = [
        ([(1, 1), (1, 2)], 1),
        ([(3, 0), (3, 1)], 1),
        ([(5, 2), (5, 3)], 2),
        ([(7, 3), (7, 4)], 2),
    ]
    isl = list(half) + [(mirror(t, 8), o + 2) for t, o in half]
    isl += [([(3, 3)], 0), ([(5, 5)], 0)]
    return build(
        4,
        hexagon(4),
        isl,
        {(0, 0), (4, 0), (8, 4), (8, 8), (4, 8), (0, 4)},
        [(1, (2, 1)), (1, (0, 2)), (2, (6, 3)), (2, (6, 2)), (3, (6, 7)), (3, (8, 6)), (4, (2, 5)), (4, (2, 6))],
    )


def almond(players: int) -> dict[str, Any]:
    """3 joueurs ; à 2 joueurs, mêmes îles : le joueur 3 devient neutre et les places 1 et 3 jouent."""
    base: list[tuple[list[Cell], int]] = [
        ([(1, 0), (2, 0)], 1),
        ([(0, 2), (0, 3)], 1),
        ([(4, 2), (5, 2)], 2),
        ([(6, 4), (7, 4)], 2),
        ([(6, 7), (7, 7)], 3),
        ([(3, 5), (3, 6)], 3),
        ([(3, 3)], 0),
        ([(5, 5)], 0),
    ]
    fleets = [
        (1, (1, 1)), (1, (1, 3)), (2, (4, 3)), (2, (6, 3)), (3, (5, 7)), (3, (4, 5)),
    ]
    if players == 2:
        seat = {0: 0, 1: 1, 2: 0, 3: 2}  # le joueur du milieu s'efface
        base = [(t, seat[o]) for t, o in base]
        fleets = [(seat[p], c) for p, c in fleets if seat[p]]
    return build(
        players,
        strip(),
        base,
        {(0, 0), (3, 0), (8, 8), (5, 8), (8, 5), (1, 4)},
        fleets,
    )


def main(dst: str) -> None:
    out = Path(dst)
    for players, board in ((2, almond(2)), (3, almond(3)), (4, four())):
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
