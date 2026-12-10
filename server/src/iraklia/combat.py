"""Résolution des combats (navals et terrestres).

Un combat est ouvert par un déplacement (`state.battle`). Le premier assaut se joue aussitôt ;
tant que les deux camps ont des unités, les joueurs qui peuvent battre en retraite sont
interrogés (le défenseur d'abord) ; sans retraite, un nouvel assaut a lieu.
"""

from __future__ import annotations

import random
from dataclasses import dataclass, replace

from .cards import Building, Creature
from .errors import require
from .events import (
    AssaultResolved,
    BattleEnded,
    Event,
    Retreated,
    RetreatOffered,
)
from .hexgrid import Hex
from .pathfinding import army_destinations
from .queries import figurine_on, forbidden_sea, minotaur_units
from .slots import count
from .state import Battle, GameState, Phase

DICE: tuple[int, ...] = (0, 1, 1, 2, 2, 3)  # les deux dés spéciaux ont ces faces


@dataclass(frozen=True)
class Retreat:
    """Abandonner le combat : vers une case de mer adjacente (mer) ou une île reliée (terre)."""

    player: int
    to: Hex | int


@dataclass(frozen=True)
class Stand:
    """Refuser de battre en retraite : le combat continue."""

    player: int


# --- calculs ------------------------------------------------------------------------------


def defenders_left(state: GameState, battle: Battle) -> int:
    if battle.kind == "sea":
        entry = state.fleets.get(battle.where)  # type: ignore[arg-type]
        return entry[1] if entry is not None and entry[0] == battle.defender else 0
    island: int = battle.where  # type: ignore[assignment]
    entry = state.troops.get(island)
    real = entry[1] if entry is not None and entry[0] == battle.defender else 0
    return real + minotaur_units(state, island, battle.defender)


def defense_bonus(state: GameState, battle: Battle) -> int:
    """+1 par Forteresse sur l'île (terre) ou par Port des îles voisines du défenseur (mer).

    Une Métropole cumule les effets de tous les bâtiments : elle compte comme l'un et l'autre.
    """
    if battle.kind == "land":
        slots = state.buildings[battle.where]  # type: ignore[index]
        return count(slots, Building.FORTRESS) + count(slots, Building.METROPOLIS)
    assert isinstance(battle.where, Hex)
    islands = {state.board.land[n] for n in battle.where.neighbors() if n in state.board.land}
    bonus = 0
    for island in islands:
        if state.island_owner.get(island) == battle.defender:
            slots = state.buildings[island]
            bonus += count(slots, Building.PORT) + count(slots, Building.METROPOLIS)
    return bonus


def valid_retreats(state: GameState, battle: Battle, player: int) -> list[Hex | int]:
    """Destinations de retraite possibles pour `player` dans ce combat."""
    if battle.kind == "sea":
        assert isinstance(battle.where, Hex)
        return [
            n
            for n in battle.where.neighbors()
            if n in state.board.sea
            and state.fleets.get(n, (player, 0))[0] == player
            and not forbidden_sea(state, n)  # ni le Kraken ni le rivage d'un Polyphème
        ]
    assert isinstance(battle.where, int)
    if player == battle.defender:
        if minotaur_units(state, battle.where, player):
            return []  # le Minotaure ne bat jamais en retraite
        if figurine_on(state, Creature.MEDUSA, battle.where) is not None:
            return []  # les troupes de l'île ne peuvent pas être déplacées
    own_fleets = [pos for pos, (owner, _) in state.fleets.items() if owner == player]
    reachable = army_destinations(state.board, own_fleets, battle.where)
    return sorted(i for i in reachable if state.island_owner.get(i) == player)


def _next_decider(state: GameState, battle: Battle, after: int | None) -> int | None:
    order = [battle.defender, battle.attacker]
    if after is not None:
        order = order[order.index(after) + 1 :]
    return next((p for p in order if valid_retreats(state, battle, p)), None)


def _remove_figurine(state: GameState, creature: Creature, island: int) -> GameState:
    gone = figurine_on(state, creature, island)
    if gone is None:
        return state
    kept = tuple(f for f in state.figurines if f is not gone)
    return replace(state, figurines=kept, creature_discard=(*state.creature_discard, gone.creature))


# --- déroulement --------------------------------------------------------------------------


def run_assaults(state: GameState, rng: random.Random) -> tuple[GameState, list[Event]]:
    """Joue des assauts jusqu'à la fin du combat ou jusqu'à une décision de retraite."""
    events: list[Event] = []
    while state.battle is not None and state.battle.deciding is None:
        battle = state.battle
        bonus = defense_bonus(state, battle)
        attacker_roll, defender_roll = rng.choice(DICE), rng.choice(DICE)
        attacker_total = attacker_roll + battle.attackers
        defenders_before = defenders_left(state, battle)
        defender_total = defender_roll + defenders_before + bonus
        attackers_before = battle.attackers
        attackers_lost = 1 if attacker_total <= defender_total else 0
        defenders_lost = 1 if defender_total <= attacker_total else 0
        state = _lose_defenders(state, battle, defenders_lost)
        battle = replace(battle, attackers=battle.attackers - attackers_lost)
        left = defenders_left(state, battle)
        events.append(
            AssaultResolved(
                battle.kind,
                battle.where,
                attacker_roll,
                defender_roll,
                bonus,
                battle.attackers,
                left,
                battle.attacker,
                battle.defender,
                attackers_before,
                defenders_before,
            )
        )
        state = replace(state, battle=battle)
        if battle.attackers == 0 or left == 0:
            state, closing = _conclude(state, battle)
            return state, events + closing
        decider = _next_decider(state, battle, after=None)
        if decider is not None:
            state = replace(state, battle=replace(battle, deciding=decider))
            events.append(RetreatOffered(decider, tuple(valid_retreats(state, battle, decider))))
    return state, events


def _lose_defenders(state: GameState, battle: Battle, lost: int) -> GameState:
    if not lost:
        return state
    if battle.kind == "sea":
        fleets = dict(state.fleets)
        owner, total = fleets[battle.where]  # type: ignore[index]
        if total - lost:
            fleets[battle.where] = (owner, total - lost)  # type: ignore[index]
        else:
            del fleets[battle.where]  # type: ignore[arg-type]
        return replace(state, fleets=fleets)
    island: int = battle.where  # type: ignore[assignment]
    troops = dict(state.troops)
    entry = troops.get(island)
    if entry is None or entry[0] != battle.defender:  # seul le Minotaure reste : il est éliminé
        return _remove_figurine(state, Creature.MINOTAUR, island)
    owner, total = entry
    if total - lost:
        troops[island] = (owner, total - lost)
    else:
        del troops[island]
    return replace(state, troops=troops)


def _conclude(state: GameState, battle: Battle) -> tuple[GameState, list[Event]]:
    """Fin du combat par élimination : le camp qui reste (s'il en reste un) tient la place."""
    left = defenders_left(state, battle)
    if battle.attackers == 0:
        winner = battle.defender if left else None
        # À terre, si tout le monde est anéanti, le défenseur garde l'île (sans troupes).
        state = replace(state, battle=None)
    else:
        winner = battle.attacker
        state = _occupy(state, battle, battle.attacker, battle.attackers)
    return state, [BattleEnded(battle.kind, battle.where, winner, "elimination")]


def _occupy(state: GameState, battle: Battle, player: int, units: int) -> GameState:
    """`player` prend la case ou l'île du combat avec `units` unités."""
    if battle.kind == "sea":
        fleets = dict(state.fleets)
        fleets[battle.where] = (player, units)  # type: ignore[index]
        return replace(state, fleets=fleets, battle=None)
    troops = dict(state.troops)
    troops[battle.where] = (player, units)  # type: ignore[index]
    owner = dict(state.island_owner)
    owner[battle.where] = player  # type: ignore[index]  # les bâtiments suivent l'île
    return replace(state, troops=troops, island_owner=owner, battle=None)


# --- décisions ----------------------------------------------------------------------------


def _deciding_battle(state: GameState, player: int) -> Battle:
    require(state.phase is Phase.ACTIONS, "ce n'est pas la phase d'actions")
    battle = state.battle
    require(battle is not None, "aucun combat en cours")
    assert battle is not None
    require(battle.deciding == player, "ce n'est pas à ce joueur de décider")
    return battle


def stand(state: GameState, a: Stand, rng: random.Random) -> tuple[GameState, list[Event]]:
    battle = _deciding_battle(state, a.player)
    following = _next_decider(state, battle, after=a.player)
    if following is not None:
        state = replace(state, battle=replace(battle, deciding=following))
        options = tuple(valid_retreats(state, battle, following))
        return state, [RetreatOffered(following, options)]
    state = replace(state, battle=replace(battle, deciding=None))
    return run_assaults(state, rng)


def retreat(state: GameState, a: Retreat) -> tuple[GameState, list[Event]]:
    battle = _deciding_battle(state, a.player)
    require(a.to in valid_retreats(state, battle, a.player), "retraite impossible vers ce lieu")
    attacker_retreats = a.player == battle.attacker
    units = battle.attackers if attacker_retreats else defenders_left(state, battle)

    if battle.kind == "sea":
        fleets = dict(state.fleets)
        if not attacker_retreats:
            del fleets[battle.where]  # type: ignore[arg-type]
        _, there = fleets.get(a.to, (a.player, 0))  # type: ignore[arg-type]
        fleets[a.to] = (a.player, there + units)  # type: ignore[index]
        state = replace(state, fleets=fleets)
    else:
        troops = dict(state.troops)
        if not attacker_retreats:
            del troops[battle.where]  # type: ignore[arg-type]
        _, there = troops.get(a.to, (a.player, 0))  # type: ignore[arg-type]
        troops[a.to] = (a.player, there + units)  # type: ignore[index]
        state = replace(state, troops=troops)

    events: list[Event] = [Retreated(a.player, a.to)]
    if attacker_retreats:
        winner = battle.defender
        state = replace(state, battle=None)
    else:
        winner = battle.attacker
        state = _occupy(state, battle, battle.attacker, battle.attackers)
    events.append(BattleEnded(battle.kind, battle.where, winner, "retreat"))
    return state, events
