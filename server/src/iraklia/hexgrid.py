"""Grille hexagonale.

Coordonnées (x, y) héritées de l'ancien Pyclades : les 6 voisins de (x, y) sont
(x±1, y), (x, y±1), (x+1, y+1) et (x-1, y-1). C'est une grille axiale standard dont l'axe r est
inversé (r = -y). Voir docs/board.md.
"""

from __future__ import annotations

from typing import NamedTuple


class Hex(NamedTuple):
    x: int
    y: int

    def neighbors(self) -> list[Hex]:
        return [Hex(self.x + dx, self.y + dy) for dx, dy in NEIGHBOR_OFFSETS]

    def distance(self, other: Hex) -> int:
        dx, dy = self.x - other.x, self.y - other.y
        if dx * dy > 0:  # même sens : la diagonale (1,1) raccourcit
            return max(abs(dx), abs(dy))
        return abs(dx) + abs(dy)


NEIGHBOR_OFFSETS: tuple[tuple[int, int], ...] = ((1, 0), (1, 1), (0, 1), (-1, 0), (-1, -1), (0, -1))
