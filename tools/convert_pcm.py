"""Importeur ponctuel : cartes .pcm de l'ancien Pyclades -> JSON Iraklia (version 1).

Usage : py tools/convert_pcm.py <dossier contenant map3.pcm map4.pcm map5.pcm> <dossier de sortie>

Le format .pcm est celui de l'ancien serveur (l'ordre des bits y est lu depuis le bit de poids
fort). Le script valide la cohérence des données et échoue bruyamment sinon.
"""

from __future__ import annotations

import json
import sys
from pathlib import Path
from typing import Any


def decode(raw: bytes, players: int) -> dict[str, Any]:
    width, height = raw[0] // 16 + 1, raw[0] % 16 + 1
    tiles: list[dict[str, Any]] = []
    fleets: list[dict[str, Any]] = []
    pos = 2
    for x in range(width):
        for y in range(height):
            b1, b2 = raw[pos], raw[pos + 1]
            pos += 2
            island_bit, horn_bit = b1 // 128, (b1 % 128) // 64
            if island_bit and horn_bit:  # 0xFFFF : hors plateau
                continue
            if island_bit:
                tiles.append({"x": x, "y": y, "kind": "land", "island": (b1 % 64) // 4})
            else:
                tiles.append({"x": x, "y": y, "kind": "sea", "horn": bool(horn_bit)})
                if b2 // 128:
                    fleets.append({"player": (b2 % 128) // 16, "x": x, "y": y})

    land: dict[int, list[list[int]]] = {}
    for t in tiles:
        if t["kind"] == "land":
            land.setdefault(t["island"], []).append([t["x"], t["y"]])

    islands: list[dict[str, Any]] = []
    armies: list[dict[str, Any]] = []
    for i in range(pos, pos + 128, 8):
        island_id = raw[i] // 16
        if island_id == 0:
            continue
        size = raw[i] % 4 + 1
        table = sorted([raw[i + 1 + t] // 16, raw[i + 1 + t] % 16] for t in range(size))
        coords = sorted(land.get(island_id, []))  # la grille fait foi
        assert len(coords) == size, f"île {island_id} : taille incohérente"
        if table != coords:
            print(f"  attention : île {island_id} : table {table} != grille {coords} (grille retenue)")
        has_owner, owner = raw[i + 5] // 128, (raw[i + 5] % 128) // 16
        islands.append(
            {
                "id": island_id,
                "tiles": coords,
                "horns": raw[i + 5] % 16,
                "owner": owner if has_owner else 0,
            }
        )
        if has_owner:
            armies.append({"player": owner, "island": island_id})

    board = {
        "version": 1,
        "players": players,
        "tiles": tiles,
        "islands": islands,
        "fleets": fleets,
        "armies": armies,
    }
    validate(board)
    return board


def validate(board: dict[str, Any]) -> None:
    land = {(t["x"], t["y"]): t["island"] for t in board["tiles"] if t["kind"] == "land"}
    sea = {(t["x"], t["y"]) for t in board["tiles"] if t["kind"] == "sea"}
    seen: set[tuple[int, int]] = set()
    for isl in board["islands"]:
        for x, y in isl["tiles"]:
            assert land.get((x, y)) == isl["id"], f"île {isl['id']} incohérente en {(x, y)}"
            seen.add((x, y))
    assert seen == set(land), "cases de terre sans île"
    ids = [isl["id"] for isl in board["islands"]]
    assert len(ids) == len(set(ids)), "identifiants d'île dupliqués"
    for f in board["fleets"]:
        assert (f["x"], f["y"]) in sea, f"flotte hors mer : {f}"
    assert {f["player"] for f in board["fleets"]} == set(range(1, board["players"] + 1))


def dump(board: dict[str, Any]) -> str:
    """JSON lisible : un élément par ligne dans chaque liste."""
    parts = []
    for key, value in board.items():
        if isinstance(value, list):
            body = ",\n".join("    " + json.dumps(v, separators=(",", ":")) for v in value)
            parts.append(f'  "{key}": [\n{body}\n  ]')
        else:
            parts.append(f'  "{key}": {json.dumps(value)}')
    return "{\n" + ",\n".join(parts) + "\n}\n"


def main(src: str, dst: str) -> None:
    for players in (3, 4, 5):
        try:
            board = decode((Path(src) / f"map{players}.pcm").read_bytes(), players)
        except AssertionError as exc:
            print(f"{players} joueurs : ignorée, carte incohérente dans l'ancien format ({exc})")
            continue
        out = Path(dst) / f"{players}p.json"
        out.write_text(dump(board), encoding="utf-8", newline="\n")
        print(out, len(board["tiles"]), "cases,", len(board["islands"]), "îles")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
