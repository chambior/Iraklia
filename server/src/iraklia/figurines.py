"""Créatures à figurine : Minotaure, Méduse, Chiron, Polyphème (sur une île) et Kraken (en mer).

Les quatre premières restent jusqu'au début du prochain tour de leur propriétaire (la carte est
alors défaussée) ; deux figurines sur la même île s'annulent. Le Kraken se joue comme un effet
instantané mais sa figurine reste en mer jusqu'à ce qu'on le rejoue.
"""

from __future__ import annotations

from dataclasses import dataclass, replace

from .cards import Creature
from .errors import require
from .events import CreatureEffect, Event
from .hexgrid import Hex
from .moves import pay
from .queries import polyphemus_shore
from .state import Figurine, GameState

ISLAND_FIGURINES = (
    Creature.MINOTAUR,
    Creature.MEDUSA,
    Creature.CHIRON,
    Creature.POLYPHEMUS,
)


@dataclass(frozen=True)
class FigurineEffect:
    """Minotaure, Méduse ou Chiron : on pose la figurine sur l'île de son choix."""

    creature: Creature
    island: int


@dataclass(frozen=True)
class PolyphemusEffect:
    """Pose la figurine puis repousse les flottes voisines : (origine, destination) pour chaque case
    occupée ; destination `None` seulement si aucun déplacement n'est possible (flotte détruite)."""

    island: int
    pushes: tuple[tuple[Hex, Hex | None], ...] = ()


@dataclass(frozen=True)
class KrakenEffect:
    """Pose le Kraken en `start` puis le fait avancer le long de `path` (1 PO de plus par case)."""

    start: Hex
    path: tuple[Hex, ...] = ()


Result = tuple[GameState, list[Event]]


def release_figurines(state: GameState, player: int) -> GameState:
    """Début du tour de `player` : ses figurines d'île quittent le plateau, cartes défaussées."""
    mine = [f for f in state.figurines if f.player == player]
    if not mine:
        return state
    return replace(
        state,
        figurines=tuple(f for f in state.figurines if f.player != player),
        creature_discard=(*state.creature_discard, *(f.creature for f in mine)),
    )


def _place(state: GameState, player: int, creature: Creature, island: int) -> GameState:
    require(island in state.board.islands, f"île {island} inconnue")
    clash = next((f for f in state.figurines if f.island == island), None)
    if clash is None:
        return replace(state, figurines=(*state.figurines, Figurine(creature, player, island)))
    # deux figurines sur la même île s'annulent : les deux cartes sont défaussées
    return replace(
        state,
        figurines=tuple(f for f in state.figurines if f is not clash),
        creature_discard=(*state.creature_discard, clash.creature, creature),
    )


def place_figurine(state: GameState, player: int, e: FigurineEffect) -> Result:
    require(
        e.creature in (Creature.MINOTAUR, Creature.MEDUSA, Creature.CHIRON),
        "créature à figurine inattendue",
    )
    state = _place(state, player, e.creature, e.island)
    return state, [CreatureEffect(player, e.creature, f"figurine posée sur l'île {e.island}")]


def _free(
    state: GameState, fleets: dict[Hex, tuple[int, int]], owner: int, origin: Hex, cell: Hex
) -> bool:
    """`cell` peut-elle recevoir la flotte de `owner` repoussée depuis `origin` ?"""
    return (
        cell in origin.neighbors()
        and cell in state.board.sea
        and cell not in polyphemus_shore(state)
        and cell != state.kraken
        and fleets.get(cell, (owner, 0))[0] == owner
    )


def polyphemus(state: GameState, player: int, e: PolyphemusEffect) -> Result:
    state = _place(state, player, Creature.POLYPHEMUS, e.island)
    if not any(f.creature is Creature.POLYPHEMUS and f.island == e.island for f in state.figurines):
        require(not e.pushes, "les deux figurines s'annulent : rien à repousser")
        return state, [CreatureEffect(player, Creature.POLYPHEMUS, "annulé par une autre figurine")]
    shore = {c for tile in state.board.islands[e.island].tiles for c in tile.neighbors()}
    occupied = {c for c in shore & set(state.board.sea) if c in state.fleets}
    pushed = [origin for origin, _ in e.pushes]
    require(
        len(pushed) == len(occupied) and set(pushed) == occupied,
        "il faut repousser chaque case occupée, une seule fois",
    )
    fleets = dict(state.fleets)
    destroyed = 0
    for origin, dest in e.pushes:
        owner, count = fleets.pop(origin)
        if dest is None:
            require(
                not any(_free(state, fleets, owner, origin, c) for c in origin.neighbors()),
                "un déplacement est possible : la flotte ne peut pas être détruite",
            )
            destroyed += count
            continue
        require(
            _free(state, fleets, owner, origin, dest), f"{dest} n'est pas une destination valable"
        )
        fleets[dest] = (owner, fleets.get(dest, (owner, 0))[1] + count)
    detail = f"flottes repoussées de l'île {e.island}, {destroyed} détruite(s)"
    return replace(state, fleets=fleets), [CreatureEffect(player, Creature.POLYPHEMUS, detail)]


def kraken(state: GameState, player: int, e: KrakenEffect) -> Result:
    for cell in (e.start, *e.path):
        require(cell in state.board.sea, f"{cell} n'est pas une case de mer")
    here = e.start
    for cell in e.path:
        require(cell in here.neighbors(), f"{cell} n'est pas voisine de {here}")
        here = cell
    state = pay(state, player, len(e.path))  # 1 PO par case d'avance
    fleets = dict(state.fleets)
    killed = 0
    for cell in (e.start, *e.path):
        killed += fleets.pop(cell, (0, 0))[1]
    detail = f"Kraken en {here}, {killed} flotte(s) détruite(s)"
    state = replace(state, fleets=fleets, kraken=here)
    return state, [CreatureEffect(player, Creature.KRAKEN, detail)]
