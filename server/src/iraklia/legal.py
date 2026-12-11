"""Coups légaux : qui doit décider, et quelles actions il peut jouer.

Base des bots à recherche (MCTS, etc.). Principe : on *génère* des actions candidates à partir de
l'état, puis on ne garde que celles que `apply` accepte. La légalité reste donc définie à un seul
endroit (le moteur) ; ce module ne fait qu'énumérer des paramètres plausibles.

Le jeu offre des paramètres continus ou combinatoires (Sylphe, Sphinx, Polyphème, Kraken…) : on
n'énumère que des variantes utiles, pas toutes. Simplifications (tout coup produit est légal, mais
certains coups légaux ne sont pas produits) :

- recruter : une unité par action (le prix ne dépend que du nombre d'unités déjà recrutées ce tour,
  donc enchaîner des actions revient au même) ;
- flottes : déplacements sans ramassage ni dépôt en route ; Sylphe : un seul déplacement ;
- Sphinx : on rachète un seul pion ; Polyphème : repousse chaque flotte vers la première case
  libre ; Kraken : se pose sur des flottes adverses (jusqu'à 3 cases voisines).
"""

from __future__ import annotations

import random
from collections.abc import Iterator
from itertools import product

from .cards import Building, Creature, God
from .combat import Retreat, Stand, valid_retreats
from .creatures import (
    SYLPH_CELLS,
    BuyCreature,
    ChimeraEffect,
    CyclopsEffect,
    DryadEffect,
    Effect,
    FatesEffect,
    GiantEffect,
    GriffinEffect,
    HarpyEffect,
    PegasusEffect,
    ReplaceCreature,
    SatyrEffect,
    SirenEffect,
    SphinxEffect,
    SylphEffect,
    creature_cost,
)
from .engine import MAX_BID, Action, EndTurn, PlaceBid, apply
from .errors import IllegalAction
from .figurines import FigurineEffect, KrakenEffect, PolyphemusEffect, _free, _place
from .hexgrid import Hex
from .movement import MAX_FLEET_STEPS, FleetStep, MoveFleets, MoveTroops
from .moves import (
    BASIC_BUILDINGS,
    GOD_BUILDING,
    Build,
    RecruitFleets,
    RecruitPhilosophers,
    RecruitPriests,
    RecruitTroops,
)
from .pathfinding import army_destinations, reachable_in
from .queries import owned_islands
from .slots import Slots, is_free, with_building
from .state import GameState, Phase

_PROBE = random.Random(0)  # `apply` ne s'en sert que pour les dés ; on jette le résultat


def current_player(state: GameState) -> int | None:
    """Joueur qui doit décider (miser, jouer son dieu, choisir une retraite), `None` si fini."""
    if state.phase is Phase.FINISHED:
        return None
    if state.phase is Phase.OFFERINGS:
        return state.displaced[0] if state.displaced else state.turn_order[state.bid_cursor]
    if state.battle is not None:
        return state.battle.deciding
    return state.action_order[state.action_cursor][0]


def legal_actions(state: GameState) -> list[Action]:
    """Toutes les actions (voir les simplifications du module) que `current_player` peut jouer."""
    player = current_player(state)
    if player is None:
        return []
    legal: dict[Action, None] = {}  # dict : dédoublonne en gardant l'ordre
    for action in _candidates(state, player):
        try:
            apply(state, action, _PROBE)
        except IllegalAction:
            continue
        legal[action] = None
    return list(legal)


def _candidates(state: GameState, player: int) -> Iterator[Action]:
    if state.phase is Phase.OFFERINGS:
        return _bids(state, player)
    if state.battle is not None:
        return _battle(state, player)
    return _turn(state, player)


# --- offrandes et combats ---------------------------------------------------------------------


def _bids(state: GameState, player: int) -> Iterator[Action]:
    me = state.player(player)
    yield PlaceBid(player, God.APOLLO)
    for god in state.gods_visible:
        first = state.bids[god].amount + 1 if god in state.bids else 1
        for amount in range(first, min(MAX_BID, me.gold + me.priests) + 1):
            yield PlaceBid(player, god, amount)


def _battle(state: GameState, player: int) -> Iterator[Action]:
    battle = state.battle
    assert battle is not None
    yield Stand(player)
    for destination in valid_retreats(state, battle, player):
        yield Retreat(player, destination)


# --- tour d'actions ---------------------------------------------------------------------------


def _turn(state: GameState, player: int) -> Iterator[Action]:
    god = state.action_order[state.action_cursor][1]
    owned = owned_islands(state, player)
    yield EndTurn(player)
    for island in owned:  # seul le premier joueur d'Apollon en a besoin ; `apply` tranche
        yield EndTurn(player, island)
    if god is God.APOLLO:
        return
    if god is God.POSEIDON:
        yield from _poseidon(state, player, owned)
    elif god is God.ARES:
        yield from _ares(state, player, owned)
    elif god is God.ZEUS:
        yield RecruitPriests(player)
        for slot in range(len(state.creature_track)):
            yield ReplaceCreature(player, slot)
    else:
        yield RecruitPhilosophers(player)
        for island in owned:  # le 4e Philosophe devient une Métropole : île à indiquer
            yield RecruitPhilosophers(player, 1, (island,))
    yield from _builds(state, player, god)
    yield from _creatures(state, player)


def _poseidon(state: GameState, player: int, owned: list[int]) -> Iterator[Action]:
    land = state.board.land
    coast = {c for c in state.board.sea if any(land.get(n) in owned for n in c.neighbors())}
    for cell in sorted(coast):
        yield RecruitFleets(player, (cell,))
    yield from _fleet_moves(state, player, MAX_FLEET_STEPS)


def _ares(state: GameState, player: int, owned: list[int]) -> Iterator[Action]:
    for island in owned:
        yield RecruitTroops(player, (island,))
    own_fleets = [pos for pos, (owner, _) in state.fleets.items() if owner == player]
    for origin, (owner, n) in sorted(state.troops.items()):
        if owner != player:
            continue
        for destination in sorted(army_destinations(state.board, own_fleets, origin)):
            for count in range(1, n + 1):
                yield MoveTroops(player, origin, destination, count)


def _fleet_moves(state: GameState, player: int, max_steps: int) -> Iterator[MoveFleets]:
    enemies = [pos for pos, (owner, _) in state.fleets.items() if owner != player]
    walls = [] if state.kraken is None else [state.kraken]
    for origin, (owner, n) in sorted(state.fleets.items()):
        if owner != player:
            continue
        paths = reachable_in(state.board, origin, max_steps, enemies, walls)
        for destination in sorted(paths):
            steps = tuple(FleetStep(cell) for cell in paths[destination])
            for count in range(1, n + 1):
                yield MoveFleets(player, origin, count, steps)


# --- bâtiments --------------------------------------------------------------------------------


def _completions(
    state: GameState, player: int, buildings: dict[int, Slots]
) -> list[tuple[int | None, tuple[tuple[int, int], ...]]]:
    """(île Métropole, bâtiments à retirer) à fournir si `buildings` réunit les 4 types."""
    owned = owned_islands(state, player)
    if not all(any(kind in buildings[i] for i in owned) for kind in BASIC_BUILDINGS):
        return [(None, ())]
    sites = [
        [(i, s) for i in owned for s, b in enumerate(buildings[i]) if b is kind]
        for kind in BASIC_BUILDINGS
    ]
    removals = [()] if all(len(found) == 1 for found in sites) else list(product(*sites))
    return [(island, remove) for island in owned for remove in removals]


def _builds(state: GameState, player: int, god: God) -> Iterator[Action]:
    building = GOD_BUILDING[god]
    for island in owned_islands(state, player):
        slots = state.buildings[island]
        for slot in range(len(slots)):
            if not is_free(slots, slot):
                continue
            after = {**state.buildings, island: with_building(slots, slot, building)}
            for metropolis, remove in _completions(state, player, after):
                yield Build(player, island, slot, metropolis, remove)


# --- créatures --------------------------------------------------------------------------------


def _creatures(state: GameState, player: int) -> Iterator[Action]:
    gold = state.player(player).gold
    for slot, creature in enumerate(state.creature_track):
        if creature is None or creature_cost(state, player, slot) > gold:
            continue
        for effect in _effects(state, player, creature):
            yield BuyCreature(player, slot, effect)


def _effects(state: GameState, player: int, creature: Creature) -> Iterator[Effect]:
    others = [p.id for p in state.players if p.id != player]
    owned = owned_islands(state, player)
    mine_at_sea = sorted(pos for pos, (owner, _) in state.fleets.items() if owner == player)
    enemy_at_sea = sorted(pos for pos, (owner, _) in state.fleets.items() if owner != player)
    match creature:
        case Creature.SIREN:
            lone = [pos for pos in enemy_at_sea if state.fleets[pos][1] == 1]
            for cell in lone:
                for take_from in (None, *mine_at_sea):  # `take_from` : réserve de flottes vide
                    yield SirenEffect(cell, take_from)
        case Creature.PEGASUS:
            for origin, (owner, n) in sorted(state.troops.items()):
                if owner != player:
                    continue
                for destination in sorted(set(state.board.islands) - {origin}):
                    for count in range(1, n + 1):
                        yield PegasusEffect(origin, destination, count)
        case Creature.GIANT:
            for island, slots in sorted(state.buildings.items()):
                for slot, building in enumerate(slots):
                    if building is not None and building is not Building.METROPOLIS:
                        yield GiantEffect(island, slot)
        case Creature.CYCLOPS:
            yield from _cyclops(state, player, owned)
        case Creature.SPHINX:
            yield from (SphinxEffect(fleets=(pos,)) for pos in mine_at_sea)
            for island, (owner, _) in sorted(state.troops.items()):
                if owner == player:
                    yield SphinxEffect(troops=(island,))
            yield SphinxEffect(priests=1)
            yield SphinxEffect(philosophers=1)
        case Creature.HARPY:
            yield from (
                HarpyEffect(island)
                for island, (owner, _) in sorted(state.troops.items())
                if owner != player
            )
        case Creature.GRIFFIN:
            yield from (GriffinEffect(p) for p in others)
        case Creature.FATES:
            yield FatesEffect()
        case Creature.SATYR:
            for target in others:
                for metropolis in (None, *owned):
                    yield SatyrEffect(target, metropolis)
        case Creature.DRYAD:
            yield from (DryadEffect(p) for p in others)
        case Creature.SYLPH:
            yield from (SylphEffect((m,)) for m in _fleet_moves(state, player, SYLPH_CELLS))
        case Creature.CHIMERA:
            for pick in sorted(set(state.creature_discard) - {Creature.CHIMERA}):
                yield from (ChimeraEffect(pick, e) for e in _effects(state, player, pick))
        case Creature.MINOTAUR | Creature.MEDUSA | Creature.CHIRON:
            yield from (FigurineEffect(creature, island) for island in sorted(state.board.islands))
        case Creature.POLYPHEMUS:
            yield from (
                _polyphemus(state, player, island) for island in sorted(state.board.islands)
            )
        case Creature.KRAKEN:  # pragma: no branch  (énumération de créatures exhaustive)
            yield from _kraken(enemy_at_sea)


def _cyclops(state: GameState, player: int, owned: list[int]) -> Iterator[Effect]:
    for island in owned:
        slots = state.buildings[island]
        for slot, current in enumerate(slots):
            for building in BASIC_BUILDINGS:
                if current not in BASIC_BUILDINGS or building is current:
                    continue
                after = {**state.buildings, island: with_building(slots, slot, building)}
                for metropolis, remove in _completions(state, player, after):
                    yield CyclopsEffect(island, slot, building, metropolis, remove)


def _polyphemus(state: GameState, player: int, island: int) -> PolyphemusEffect:
    """Pose la figurine ; chaque flotte voisine est repoussée vers la première case libre."""
    placed = _place(state, player, Creature.POLYPHEMUS, island)
    if not any(f.creature is Creature.POLYPHEMUS and f.island == island for f in placed.figurines):
        return PolyphemusEffect(island)  # annulée par une autre figurine : rien à repousser
    shore = {c for tile in state.board.islands[island].tiles for c in tile.neighbors()}
    fleets = dict(state.fleets)
    pushes: list[tuple[Hex, Hex | None]] = []
    for origin in sorted(shore & set(state.board.sea) & set(fleets)):
        owner, count = fleets.pop(origin)
        free = [c for c in origin.neighbors() if _free(placed, fleets, owner, origin, c)]
        destination = free[0] if free else None
        if destination is not None:
            fleets[destination] = (owner, fleets.get(destination, (owner, 0))[1] + count)
        pushes.append((origin, destination))
    return PolyphemusEffect(island, tuple(pushes))


def _kraken(enemy_at_sea: list[Hex]) -> Iterator[Effect]:
    enemies = set(enemy_at_sea)
    for start in enemy_at_sea:
        yield KrakenEffect(start)
        for first in sorted(set(start.neighbors()) & enemies):
            yield KrakenEffect(start, (first,))
            for second in sorted(set(first.neighbors()) & (enemies - {start})):
                yield KrakenEffect(start, (first, second))
