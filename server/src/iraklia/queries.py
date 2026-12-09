"""Questions simples sur un état de partie (fonctions pures, sans effet de bord)."""

from __future__ import annotations

from .cards import Building
from .slots import count as slots_count
from .state import GameState


def owned_islands(state: GameState, player: int) -> list[int]:
    return [i for i, owner in state.island_owner.items() if owner == player]


def metropolis_count(state: GameState, player: int) -> int:
    return sum(
        slots_count(slots, Building.METROPOLIS)
        for island, slots in state.buildings.items()
        if state.island_owner.get(island) == player
    )
