"""Déplacements : flottes (Poséidon) et troupes (Arès). Chaque action coûte 1 PO.

Entrer dans une case de mer ou sur une île occupée par un adversaire déclenche un combat : il est
enregistré dans `state.battle` et doit être résolu avant toute autre action.
"""

from __future__ import annotations

from dataclasses import dataclass, replace

from .cards import Creature, God
from .errors import require
from .events import (
    BattleStarted,
    Event,
    FleetsMoved,
    IslandCaptured,
    TroopsMoved,
)
from .hexgrid import Hex
from .moves import acting_god, pay
from .pathfinding import army_destinations
from .queries import (
    figurine_on,
    forbidden_sea,
    metropolis_count,
    minotaur_units,
    owned_islands,
)
from .slots import has_metropolis
from .state import Battle, GameState

MOVE_COST = 1
MAX_FLEET_STEPS = 3


@dataclass(frozen=True)
class FleetStep:
    """Un pas du groupe de flottes. À l'arrivée : on ramasse `pickup` flottes amies qui y sont,
    puis on laisse `drop` flottes sur place."""

    to: Hex
    pickup: int = 0
    drop: int = 0


@dataclass(frozen=True)
class MoveFleets:
    """Poséidon : `count` flottes partent de `origin` et avancent d'au plus 3 cases."""

    player: int
    origin: Hex
    count: int
    steps: tuple[FleetStep, ...]


@dataclass(frozen=True)
class MoveTroops:
    """Arès : `count` troupes d'une île vers une autre, reliée par une chaîne de flottes amies."""

    player: int
    origin: int
    destination: int
    count: int


def move_fleets(state: GameState, a: MoveFleets) -> tuple[GameState, list[Event]]:
    require(acting_god(state, a.player) is God.POSEIDON, "seul Poséidon déplace des flottes")
    require(1 <= len(a.steps) <= MAX_FLEET_STEPS, "un déplacement fait 1 à 3 cases")
    state, events = fleet_group_move(state, a)
    return pay(state, a.player, MOVE_COST), events


def fleet_group_move(state: GameState, a: MoveFleets) -> tuple[GameState, list[Event]]:
    """Déplace un groupe de flottes (sans limite de pas ni coût) : cœur de Poséidon et de Zéphyr."""
    require(len(a.steps) >= 1, "un déplacement fait au moins une case")
    here = state.fleets.get(a.origin)
    require(here is not None and here[0] == a.player, "aucune flotte du joueur à l'origine")
    assert here is not None
    require(1 <= a.count <= here[1], "pas assez de flottes à l'origine")

    fleets = dict(state.fleets)
    _remove(fleets, a.origin, a.count)
    group, position = a.count, a.origin
    path: list[Hex] = []
    battle: Battle | None = None
    for index, step in enumerate(a.steps):
        require(group > 0, "plus aucune flotte à déplacer")
        require(step.to in position.neighbors(), f"{step.to} n'est pas voisine de {position}")
        require(step.to in state.board.sea, f"{step.to} n'est pas une case de mer")
        require(step.to != state.kraken, "le Kraken interdit cette case")
        path.append(step.to)
        position = step.to
        occupant = fleets.get(position)
        if occupant is not None and occupant[0] != a.player:
            require(index == len(a.steps) - 1, "un déplacement s'arrête devant une flotte adverse")
            require(step.pickup == 0 and step.drop == 0, "rien à ramasser ni à laisser au combat")
            battle = Battle("sea", position, a.player, group, occupant[0])
            group = 0
            break
        if step.pickup:
            require(
                occupant is not None and occupant[1] >= step.pickup,
                f"pas {step.pickup} flotte(s) amie(s) à ramasser en {position}",
            )
            _remove(fleets, position, step.pickup)
            group += step.pickup
        require(0 <= step.drop <= group, "on ne peut laisser que des flottes du groupe")
        if step.drop:
            require(not forbidden_sea(state, position), "aucune flotte ne peut s'arrêter ici")
            _add(fleets, position, a.player, step.drop)
            group -= step.drop
    if group:
        require(not forbidden_sea(state, position), "aucune flotte ne peut s'arrêter ici")
        _add(fleets, position, a.player, group)

    state = replace(state, fleets=fleets, battle=battle)
    events: list[Event] = [FleetsMoved(a.player, a.origin, tuple(path))]
    if battle is not None:
        events.append(
            BattleStarted("sea", battle.where, a.player, battle.attackers, battle.defender)
        )
    return state, events


def _remove(fleets: dict[Hex, tuple[int, int]], pos: Hex, count: int) -> None:
    owner, total = fleets[pos]
    if total == count:
        del fleets[pos]
    else:
        fleets[pos] = (owner, total - count)


def _add(fleets: dict[Hex, tuple[int, int]], pos: Hex, player: int, count: int) -> None:
    _, total = fleets.get(pos, (player, 0))
    fleets[pos] = (player, total + count)


def can_attack_last_island(state: GameState, attacker: int, island: int) -> bool:
    """On n'attaque pas la dernière île d'un joueur, sauf si la conquête fait gagner l'attaquant."""
    target = 3 if state.player_count == 2 else 2
    gain = 1 if has_metropolis(state.buildings[island]) else 0
    return metropolis_count(state, attacker) + gain >= target


def move_troops(state: GameState, a: MoveTroops) -> tuple[GameState, list[Event]]:
    require(acting_god(state, a.player) is God.ARES, "seul Arès déplace des troupes")
    require(a.origin != a.destination, "l'île de départ et d'arrivée sont identiques")
    here = state.troops.get(a.origin)
    require(here is not None and here[0] == a.player, "aucune troupe du joueur sur l'île de départ")
    assert here is not None
    require(1 <= a.count <= here[1], "pas assez de troupes sur l'île de départ")
    require(a.destination in state.board.islands, f"île {a.destination} inconnue")
    own_fleets = [pos for pos, (owner, _) in state.fleets.items() if owner == a.player]
    require(
        a.destination in army_destinations(state.board, own_fleets, a.origin),
        "aucune chaîne de flottes amies ne mène à cette île",
    )

    state, events = land_troops(state, a)
    return pay(state, a.player, MOVE_COST), events


def land_troops(state: GameState, a: MoveTroops) -> tuple[GameState, list[Event]]:
    """Débarque `a.count` troupes de `a.origin` sur `a.destination` (sans chaîne ni coût).

    Prise sans combat d'une île vide, combat sur une île défendue, règle de la dernière île.
    """
    here = state.troops.get(a.origin)
    require(here is not None and here[0] == a.player, "aucune troupe du joueur sur l'île de départ")
    assert here is not None
    require(1 <= a.count <= here[1], "pas assez de troupes sur l'île de départ")
    require(a.destination in state.board.islands, f"île {a.destination} inconnue")
    require(a.origin != a.destination, "l'île de départ et d'arrivée sont identiques")
    require(
        figurine_on(state, Creature.MEDUSA, a.origin) is None,
        "Méduse immobilise les troupes de cette île",
    )
    owner = state.island_owner.get(a.destination, 0)
    defenders = state.troops.get(a.destination)
    if (
        defenders is None
        and owner not in (0, a.player)
        and minotaur_units(state, a.destination, owner)
    ):
        defenders = (owner, 0)  # le Minotaure seul défend l'île
    hostile_owner = owner not in (0, a.player)
    if hostile_owner:
        require(
            len(owned_islands(state, owner)) > 1
            or can_attack_last_island(state, a.player, a.destination),
            "on n'attaque pas la dernière île d'un joueur",
        )

    troops = dict(state.troops)
    if here[1] == a.count:
        del troops[a.origin]  # l'île reste au joueur (marqueur territoire)
    else:
        troops[a.origin] = (a.player, here[1] - a.count)

    island_owner = dict(state.island_owner)
    battle: Battle | None = None
    events: list[Event] = [TroopsMoved(a.player, a.origin, a.destination, a.count)]
    if defenders is not None and defenders[0] != a.player:
        battle = Battle("land", a.destination, a.player, a.count, defenders[0])
        events.append(BattleStarted("land", a.destination, a.player, a.count, defenders[0]))
    else:
        total = defenders[1] if defenders is not None else 0
        troops[a.destination] = (a.player, total + a.count)
        if owner != a.player:  # île vide : prise sans combat, même avec une Forteresse
            island_owner[a.destination] = a.player
            events.append(IslandCaptured(a.player, a.destination))

    return replace(state, troops=troops, island_owner=island_owner, battle=battle), events
