"""Fabrique de plateaux minuscules pour les tests (sans passer par un fichier)."""

from __future__ import annotations

from typing import Any

from iraklia.board import Board


def make_board(
    sea: list[tuple[int, int]],
    islands: dict[int, list[tuple[int, int]]],
    fleets: list[tuple[int, int, int]] | None = None,
    players: int = 2,
) -> Board:
    data: dict[str, Any] = {
        "version": 1,
        "players": players,
        "tiles": [{"x": x, "y": y, "kind": "sea"} for x, y in sea]
        + [
            {"x": x, "y": y, "kind": "land", "island": i}
            for i, tiles in islands.items()
            for x, y in tiles
        ],
        "islands": [
            {"id": i, "tiles": [list(t) for t in tiles], "horns": 0, "owner": 0}
            for i, tiles in islands.items()
        ],
        "fleets": [{"player": p, "x": x, "y": y} for p, x, y in fleets or []],
        "armies": [],
    }
    return Board.from_dict(data)
