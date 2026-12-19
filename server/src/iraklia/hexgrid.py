"""Hex grid.

(x, y) coordinates inherited from the old Pyclades: the 6 neighbours of (x, y) are
(x±1, y), (x, y±1), (x+1, y+1) and (x-1, y-1). This is a standard axial grid with the r axis
flipped (r = -y). See docs/board.md.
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
        if dx * dy > 0:  # same direction: the (1,1) diagonal is a shortcut
            return max(abs(dx), abs(dy))
        return abs(dx) + abs(dy)


NEIGHBOR_OFFSETS: tuple[tuple[int, int], ...] = ((1, 0), (1, 1), (0, 1), (-1, 0), (-1, -1), (0, -1))
