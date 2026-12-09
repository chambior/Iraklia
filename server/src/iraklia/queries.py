"""Questions simples sur un état de partie (fonctions pures, sans effet de bord)."""

from __future__ import annotations

from .cards import Building, Creature
from .hexgrid import Hex
from .slots import count as slots_count
from .state import Figurine, GameState


def owned_islands(state: GameState, player: int) -> list[int]:
    return [i for i, owner in state.island_owner.items() if owner == player]


def metropolis_count(state: GameState, player: int) -> int:
    return sum(
        slots_count(slots, Building.METROPOLIS)
        for island, slots in state.buildings.items()
        if state.island_owner.get(island) == player
    )


def figurine_on(state: GameState, creature: Creature, island: int) -> Figurine | None:
    return next((f for f in state.figurines if f.creature is creature and f.island == island), None)


def minotaur_units(state: GameState, island: int, player: int) -> int:
    """Le Minotaure compte comme 2 troupes pour son propriétaire, sur l'île où il se trouve."""
    f = figurine_on(state, Creature.MINOTAUR, island)
    return 2 if f is not None and f.player == player else 0


def polyphemus_shore(state: GameState) -> set[Hex]:
    """Cases de mer voisines d'une île habitée par Polyphème : aucune flotte ne peut y accoster."""
    cells: set[Hex] = set()
    for f in state.figurines:
        if f.creature is Creature.POLYPHEMUS:
            for tile in state.board.islands[f.island].tiles:
                cells.update(tile.neighbors())
    return {c for c in cells if c in state.board.sea}


def forbidden_sea(state: GameState, cell: Hex) -> bool:
    """Case où aucune flotte ne peut s'arrêter : Kraken, ou rivage d'un Polyphème."""
    return cell == state.kraken or cell in polyphemus_shore(state)
