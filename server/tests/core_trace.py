"""Traces de référence pour le cœur de règles C++ (core/tests/data/offerings_traces.json).

Chaque trace est une partie jouée par le moteur Python : l'état initial, puis chaque action avec
ses événements et l'état obtenu. Le cœur C++ rejoue la même partie et doit trouver exactement les
mêmes états et événements : c'est le test différentiel (core/tests/test_trace.cpp).

Le hasard n'est pas reproductible d'un langage à l'autre (Mersenne Twister, algorithme de
`sample`) : on enregistre donc chaque tirage (`draws`) et le C++ les rejoue dans l'ordre.

Régénérer : `python -m tests.core_trace` depuis server/ ; un test vérifie qu'il est à jour.

Divergence assumée : `OfferingsPaid.payments` est trié par joueur (le moteur Python suit l'ordre
d'insertion des offrandes, sans signification de jeu).
"""

import json
import random
from collections.abc import Callable, Iterable
from dataclasses import replace
from pathlib import Path
from typing import Any

from iraklia import creatures
from iraklia.board import load_map
from iraklia.cards import ALL_CREATURES, MAIN_GODS, Building, Creature, God
from iraklia.combat import Retreat, Stand, valid_retreats
from iraklia.creatures import (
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
)
from iraklia.cycle import arrange_gods, refresh_creatures
from iraklia.engine import Action, EndTurn, IllegalAction, PlaceBid, apply, new_game
from iraklia.events import Event, OfferingsPaid
from iraklia.figurines import FigurineEffect, KrakenEffect, PolyphemusEffect
from iraklia.hexgrid import Hex
from iraklia.legal import legal_actions
from iraklia.movement import FleetStep, MoveFleets, MoveTroops
from iraklia.moves import (
    BASIC_BUILDINGS,
    GOD_BUILDING,
    Build,
    RecruitFleets,
    RecruitPhilosophers,
    RecruitPriests,
    RecruitTroops,
)
from iraklia.pathfinding import army_destinations
from iraklia.queries import owned_islands, polyphemus_shore
from iraklia.serial import to_data
from iraklia.slots import has_metropolis, with_building, with_metropolis
from iraklia.state import Figurine, GameState, Phase

DATA = Path(__file__).parents[2] / "core" / "tests" / "data"
TRACES = DATA / "offerings_traces.json"
CYCLE_TRACES = DATA / "cycle_traces.json"
GAME_TRACES = DATA / "game_traces.json"

SCENARIOS = [(players, seed) for players in (2, 3, 4, 5) for seed in (1, 2, 3)]


class RecordingRandom(random.Random):
    """Un `random.Random` qui note chaque mélange (`sample`) et chaque dé (`choice`)."""

    def __init__(self, seed: int) -> None:
        super().__init__(seed)
        self.draws: list[dict[str, Any]] = []

    def sample(self, population, k, *, counts=None):  # type: ignore[no-untyped-def]
        assert counts is None and k == len(population), "seuls les mélanges complets sont gérés"
        indices = super().sample(range(len(population)), k)
        self.draws.append({"op": "shuffle", "perm": indices})
        return [population[i] for i in indices]

    def choice(self, seq):  # type: ignore[no-untyped-def]
        face = super().choice(seq)
        self.draws.append({"op": "die", "face": face})
        return face


class _ReshuffleRandom:
    """Remplace `random` dans `iraklia.creatures` : `ReplaceCreature` remélange la défausse avec un
    `random.Random(len(défausse))` à part, qu'on enregistre comme les autres tirages (le C++ utilise
    le hasard du jeu : voir docs/adr/0003-coeur-cpp.md)."""

    def __init__(self, recorder: RecordingRandom) -> None:
        self._recorder = recorder

    def Random(self, seed: int) -> RecordingRandom:  # noqa: N802 (imite le module random)
        shuffler = RecordingRandom(seed)
        shuffler.draws = self._recorder.draws  # même liste : l'ordre des tirages est conservé
        return shuffler


def _apply(state: GameState, action: Action, rng: RecordingRandom) -> tuple[GameState, list[Event]]:
    real = creatures.random  # type: ignore[attr-defined]
    setattr(creatures, "random", _ReshuffleRandom(rng))  # noqa: B010
    try:
        return apply(state, action, rng)
    finally:
        setattr(creatures, "random", real)  # noqa: B010


def _name(value: Any) -> Any:
    return None if value is None else value.value


def _where(where: Hex | int) -> Any:
    return [where.x, where.y] if isinstance(where, Hex) else where


def _battle(state: GameState) -> Any:
    b = state.battle
    if b is None:
        return None
    return [b.kind, _where(b.where), b.attacker, b.attackers, b.defender, b.deciding]


def snapshot(state: GameState) -> dict[str, Any]:
    """État complet, au format canonique partagé avec `iraklia::snapshot` (core/src/json_io.cpp)."""
    return {
        "cycle": state.cycle,
        "phase": state.phase.value,
        "players": [[p.gold, p.priests, p.philosophers] for p in state.players],
        "island_owner": sorted([i, o] for i, o in state.island_owner.items()),
        "buildings": sorted([i, [_name(b) for b in slots]] for i, slots in state.buildings.items()),
        "extra_prosperity": sorted([i, n] for i, n in state.extra_prosperity.items() if n),
        "troops": sorted([i, owner, n] for i, (owner, n) in state.troops.items()),
        "fleets": sorted([pos.x, pos.y, owner, n] for pos, (owner, n) in state.fleets.items()),
        "turn_order": list(state.turn_order),
        "creature_track": [_name(c) for c in state.creature_track],
        "creature_draw": [_name(c) for c in state.creature_draw],
        "creature_discard": [_name(c) for c in state.creature_discard],
        "gods_visible": [g.value for g in state.gods_visible],
        "gods_hidden": [g.value for g in state.gods_hidden],
        "bids": sorted([g.value, b.player, b.amount] for g, b in state.bids.items()),
        "apollo_order": list(state.apollo_order),
        "bid_cursor": state.bid_cursor,
        "displaced": None
        if state.displaced is None
        else [state.displaced[0], state.displaced[1].value, state.displaced[2]],
        "action_order": [[p, g.value] for p, g in state.action_order],
        "action_cursor": state.action_cursor,
        "turn": [state.turn.recruited, state.turn.temple_discount_used],
        "battle": _battle(state),
        "figurines": [[f.creature.value, f.player, f.island] for f in state.figurines],
        "kraken": None if state.kraken is None else [state.kraken.x, state.kraken.y],
        "winners": sorted(state.winners),
    }


def _legal(state: GameState) -> list[Any]:
    """Les coups légaux de `legal.py` (le C++ doit produire exactement les mêmes)."""
    return [to_data(action) for action in legal_actions(state)]


def event_data(event: Event) -> dict[str, Any]:
    data = to_data(event)
    if isinstance(event, OfferingsPaid):
        data["payments"] = sorted(data["payments"])
    return data  # type: ignore[no-any-return]


def _random_bid(state: GameState, rng: random.Random) -> PlaceBid:
    """Une mise au hasard, souvent illégale : le C++ doit refuser les mêmes."""
    player = state.displaced[0] if state.displaced else state.turn_order[state.bid_cursor]
    if rng.random() < 0.3:
        return PlaceBid(player, God.APOLLO, 0 if rng.random() < 0.85 else 2)
    god = rng.choice([*state.gods_visible, *MAIN_GODS])  # parfois un dieu caché
    return PlaceBid(player, god, rng.randrange(0, 23))


def _random_end_turn(state: GameState, rng: random.Random, sloppy: bool) -> EndTurn:
    """Un EndTurn presque toujours correct ; `sloppy` ajoute des erreurs (mauvais joueur, île)."""
    player, god = state.action_order[state.action_cursor]
    first_apollo = (
        next(i for i, (_, g) in enumerate(state.action_order) if g is God.APOLLO)
        if (god is God.APOLLO)
        else -1
    )
    owned = [i for i, o in state.island_owner.items() if o == player]
    island = rng.choice(owned) if first_apollo == state.action_cursor and owned else None
    if sloppy:
        roll = rng.random()
        if roll < 0.08:
            player = rng.choice([p for p in range(1, state.player_count + 1) if p != player])
        elif roll < 0.16:
            island = rng.choice(
                list(state.board.islands)
            )  # souvent une île qui n'est pas la sienne
        elif roll < 0.2:
            island = None if island is not None else rng.choice(list(state.board.islands))
    return EndTurn(player, island)


def _enemy_fleets(state: GameState, player: int) -> set[Hex]:
    return {pos for pos, (owner, _) in state.fleets.items() if owner != player}


def _random_recruit_fleets(
    state: GameState, player: int, rng: random.Random, sloppy: bool
) -> Action:
    enemy = _enemy_fleets(state, player)
    land = state.board.land
    near = sorted(
        (
            pos
            for pos in state.board.sea
            if pos not in enemy
            and any(state.island_owner.get(land.get(n, 0)) == player for n in pos.neighbors())
        ),
        key=lambda h: (h.x, h.y),
    )
    seas = [rng.choice(near) for _ in range(rng.choice([1, 1, 2, 3, 4]))] if near else []
    if sloppy and rng.random() < 0.4:
        anywhere = sorted(state.board.sea - enemy, key=lambda h: (h.x, h.y))
        kind = rng.random()
        del seas[3:]  # une action porte 4 cases au plus
        if kind < 0.6:
            seas.append(rng.choice(anywhere))  # souvent trop loin de ses îles
        elif kind < 0.8:
            seas.append(rng.choice(sorted(land, key=lambda h: (h.x, h.y))))  # de la terre
    return RecruitFleets(player, tuple(seas))


def _random_build(
    state: GameState, player: int, god: God, rng: random.Random, sloppy: bool
) -> Build:
    owned = owned_islands(state, player)
    island = (
        rng.choice(owned) if owned and not (sloppy and rng.random() < 0.1) else rng.randrange(1, 16)
    )
    size = len(state.board.islands[island].tiles) if island in state.board.islands else 1
    slot = rng.randrange(size) if not (sloppy and rng.random() < 0.1) else rng.randrange(0, 6)
    # Les Métropoles : on prévoit l'effet pour fournir `metropolis_island` et, parfois, `remove`.
    after = dict(state.buildings)
    if island in after and 0 <= slot < len(after[island]):
        slots = list(after[island])
        slots[slot] = GOD_BUILDING.get(god)
        after[island] = tuple(slots)
    sites = {
        kind: [(i, s) for i in owned for s, b in enumerate(after[i]) if b is kind]
        for kind in BASIC_BUILDINGS
    }
    complete = all(sites.values())
    metropolis = rng.choice(owned) if owned and (complete or rng.random() < 0.3) else None
    remove: tuple[tuple[int, int], ...] = ()
    if complete and (rng.random() < 0.5 or any(len(v) > 1 for v in sites.values())):
        remove = tuple(rng.choice(v) for v in sites.values())
    elif sloppy and rng.random() < 0.1:
        remove = ((island, slot),) * rng.choice([1, 4])
    return Build(player, island, slot, metropolis, remove)


def _random_philosophers(
    state: GameState, player: int, rng: random.Random, sloppy: bool
) -> RecruitPhilosophers:
    count = rng.choice([1, 1, 2]) if not (sloppy and rng.random() < 0.1) else rng.choice([0, 3])
    owned = owned_islands(state, player)
    triggers = (state.player(player).philosophers + count) // 4
    free = [i for i in owned if not has_metropolis(state.buildings[i])]
    islands = tuple(rng.choice(free or owned or [1]) for _ in range(triggers))
    if sloppy and rng.random() < 0.15:
        islands = islands + (rng.randrange(1, 16),) if rng.random() < 0.5 else ()
    return RecruitPhilosophers(player, count, islands)


def _random_move_fleets(
    state: GameState, player: int, rng: random.Random, sloppy: bool
) -> Action | None:
    mine = sorted(
        (p for p, (o, _) in state.fleets.items() if o == player), key=lambda h: (h.x, h.y)
    )
    if not mine:
        return None
    origin = rng.choice(mine)
    count = rng.randint(1, state.fleets[origin][1])
    steps: list[FleetStep] = []
    here = origin
    for _ in range(rng.choice([1, 2, 3])):
        around = [n for n in here.neighbors() if n in state.board.sea]
        if sloppy and rng.random() < 0.05:
            around = sorted(state.board.sea, key=lambda h: (h.x, h.y))  # souvent trop loin
        here = rng.choice(around)
        pickup = rng.choice([0, 0, 1, 2]) if rng.random() < 0.4 else 0
        drop = rng.choice([0, 0, 1, 2]) if rng.random() < 0.4 else 0
        steps.append(FleetStep(here, pickup, drop))
    return MoveFleets(player, origin, count, tuple(steps))


def _random_move_troops(
    state: GameState, player: int, rng: random.Random, sloppy: bool
) -> Action | None:
    mine = sorted(i for i, (o, _) in state.troops.items() if o == player)
    if not mine:
        return None
    origin = rng.choice(mine)
    fleets = [p for p, (o, _) in state.fleets.items() if o == player]
    reachable = sorted(army_destinations(state.board, fleets, origin))
    if reachable and not (sloppy and rng.random() < 0.2):
        destination = rng.choice(reachable)
    else:
        destination = rng.randrange(0, 17) if sloppy else rng.choice(list(state.board.islands))
    return MoveTroops(player, origin, destination, rng.randint(1, state.troops[origin][1]))


def _or_end_turn(
    state: GameState, action: Action | None, rng: random.Random, sloppy: bool
) -> Action:
    return _random_end_turn(state, rng, sloppy) if action is None else action


def _random_battle_action(state: GameState, rng: random.Random, sloppy: bool) -> Action:
    """Un combat attend une décision : retraite (souvent), maintien, ou un coup qui n'a pas lieu."""
    battle = state.battle
    assert battle is not None and battle.deciding is not None
    decider = battle.deciding
    if sloppy and rng.random() < 0.12:  # tout sauf une décision : refusé pendant un combat
        other = rng.choice([p for p in range(1, state.player_count + 1) if p != decider])
        wrong: list[Action] = [
            _random_end_turn(state, rng, False),
            Stand(other),
            Retreat(other, rng.choice(sorted(state.board.sea, key=lambda h: (h.x, h.y)))),
            Retreat(decider, 99),
            Retreat(decider, rng.choice(sorted(state.board.sea, key=lambda h: (h.x, h.y)))),
        ]
        return rng.choice(wrong)
    options = valid_retreats(state, battle, decider)
    if options and rng.random() < 0.45:
        return Retreat(decider, rng.choice(options))
    return Stand(decider)


IMPLEMENTED_EFFECTS = {
    Creature.FATES,
    Creature.SIREN,
    Creature.PEGASUS,
    Creature.GIANT,
    Creature.CYCLOPS,
    Creature.SPHINX,
    Creature.HARPY,
    Creature.GRIFFIN,
    Creature.SATYR,
    Creature.DRYAD,
    Creature.SYLPH,
    Creature.CHIMERA,
    Creature.MINOTAUR,
    Creature.MEDUSA,
    Creature.CHIRON,
    Creature.POLYPHEMUS,
    Creature.KRAKEN,
}  # les effets portés en C++ : toutes les créatures


def _cells(cells: Iterable[Hex]) -> list[Hex]:
    return sorted(cells, key=lambda h: (h.x, h.y))


def _random_polyphemus(
    state: GameState, player: int, rng: random.Random, wild: bool
) -> PolyphemusEffect:
    """Pose Polyphème et repousse chaque flotte du rivage vers une case libre voisine (ou, si rien
    n'est possible, la détruit) ; `wild` : on oublie une case, ou on repousse n'importe où."""
    island = rng.choice(sorted(state.board.islands))
    if any(f.island == island for f in state.figurines):
        return PolyphemusEffect(island, ())  # deux figurines s'annulent
    placed = replace(
        state, figurines=(*state.figurines, Figurine(Creature.POLYPHEMUS, player, island))
    )
    shore = polyphemus_shore(placed)
    own = {c for t in state.board.islands[island].tiles for c in t.neighbors()} & set(
        state.board.sea
    )
    fleets = dict(state.fleets)
    pushes: list[tuple[Hex, Hex | None]] = []
    for origin in _cells(c for c in own if c in fleets):
        owner, count = fleets.pop(origin)
        free = [
            n
            for n in _cells(origin.neighbors())
            if n in state.board.sea
            and n not in shore
            and n != state.kraken
            and fleets.get(n, (owner, 0))[0] == owner
        ]
        dest = rng.choice(free) if free else None
        if wild and rng.random() < 0.15:
            dest = rng.choice(_cells(state.board.sea))
        if dest is not None:
            fleets[dest] = (owner, fleets.get(dest, (owner, 0))[1] + count)
        pushes.append((origin, dest))
    if wild and pushes and rng.random() < 0.2:
        pushes.pop()
    return PolyphemusEffect(island, tuple(pushes[:12]))


def _random_sylph(state: GameState, player: int, rng: random.Random, wild: bool) -> SylphEffect:
    """Un à trois déplacements qui se suivent (chacun repart d'où le précédent s'est arrêté)."""
    mine = _cells(p for p, (o, _) in state.fleets.items() if o == player)
    seas = _cells(state.board.sea)
    here = rng.choice(mine or seas)
    moves: list[MoveFleets] = []
    cells = 0
    for _ in range(rng.choice([1, 1, 2, 3])):
        length = min(rng.choice([1, 2, 3, 4]), 10 - cells)
        if length == 0:
            break
        count = rng.randint(1, state.fleets[here][1]) if here in state.fleets else 1
        steps: list[FleetStep] = []
        origin = here
        for _ in range(length):
            around = [n for n in here.neighbors() if n in state.board.sea]
            here = rng.choice(seas if wild and rng.random() < 0.1 else around)
            steps.append(FleetStep(here, rng.choice([0, 0, 0, 1]), rng.choice([0, 0, 0, 1])))
        cells += length
        moves.append(MoveFleets(player, origin, min(count, 15), tuple(steps)))
    return SylphEffect(tuple(moves))


def _random_effect(
    state: GameState, player: int, creature: Creature, rng: random.Random, sloppy: bool
) -> Effect:
    """Des paramètres le plus souvent valables pour `creature` ; `sloppy` en gâte quelques-uns."""
    islands = sorted(state.board.islands)
    owned = owned_islands(state, player)
    others = [p for p in range(1, state.player_count + 1) if p != player]
    wild = sloppy and rng.random() < 0.15
    me = state.player(player)
    match creature:
        case Creature.SIREN:
            lone = _cells(p for p, (o, n) in state.fleets.items() if o != player and n == 1)
            target = rng.choice(lone or _cells(state.board.sea))
            mine = _cells(p for p, (o, _) in state.fleets.items() if o == player)
            full = sum(n for o, n in state.fleets.values() if o == player) >= 8
            take: Hex | None = rng.choice(mine) if mine and (full or wild) else None
            if wild and rng.random() < 0.3:
                take = rng.choice(_cells(state.board.land))  # une case qui n'est pas de la mer
            return SirenEffect(target, take)
        case Creature.PEGASUS:
            camps = sorted(i for i, (o, _) in state.troops.items() if o == player)
            origin = rng.choice(camps or islands)
            count = rng.randint(1, state.troops[origin][1]) if origin in state.troops else 1
            return PegasusEffect(origin, rng.choice(islands + ([0, 17] if wild else [])), count)
        case Creature.GIANT:
            island = rng.choice(islands)
            return GiantEffect(island, rng.randrange(len(state.board.islands[island].tiles) + wild))
        case Creature.CYCLOPS:
            island = rng.choice(owned or islands)
            slot = rng.randrange(len(state.board.islands[island].tiles) + wild)
            building = rng.choice(BASIC_BUILDINGS)
            metropolis = rng.choice(owned) if owned and rng.random() < 0.6 else None
            remove: tuple[tuple[int, int], ...] = ()
            if wild:
                remove = ((island, slot),) * rng.choice([1, 4])
            return CyclopsEffect(island, slot, building, metropolis, remove)
        case Creature.SPHINX:
            fleets = [p for p, (o, n) in state.fleets.items() for _ in range(n) if o == player]
            troops = [i for i, (o, n) in state.troops.items() for _ in range(n) if o == player]
            sold_fleets = tuple(rng.sample(fleets, rng.randint(0, min(len(fleets), 3))))
            sold_troops = tuple(rng.sample(troops, rng.randint(0, min(len(troops), 3))))
            priests = rng.randint(0, min(me.priests, 2) + wild)
            philosophers = rng.randint(0, min(me.philosophers, 2) + wild)
            return SphinxEffect(sold_fleets, sold_troops, priests, philosophers)
        case Creature.HARPY:
            hostile = sorted(i for i, (o, _) in state.troops.items() if o != player)
            return HarpyEffect(rng.choice(hostile if hostile and not wild else islands))
        case Creature.GRIFFIN:
            return GriffinEffect(rng.choice(others + ([player] if wild else [])))
        case Creature.SATYR:
            free = [i for i in owned if not has_metropolis(state.buildings[i])]
            fourth = me.philosophers + 1 == 4
            metropolis = rng.choice(free or owned) if owned and (fourth or wild) else None
            return SatyrEffect(rng.choice(others + ([player] if wild else [])), metropolis)
        case Creature.DRYAD:
            return DryadEffect(rng.choice(others + ([player] if wild else [])))
        case Creature.SYLPH:
            return _random_sylph(state, player, rng, wild)
        case Creature.MINOTAUR | Creature.MEDUSA | Creature.CHIRON:
            return FigurineEffect(creature, rng.choice(islands + ([0, 99] if wild else [])))
        case Creature.POLYPHEMUS:
            return _random_polyphemus(state, player, rng, wild)
        case Creature.KRAKEN:
            seas = _cells(state.board.sea)
            here = rng.choice(seas)
            start, path = here, []
            for _ in range(rng.choice([0, 1, 2, 3])):
                around = [n for n in here.neighbors() if n in state.board.sea]
                here = rng.choice(seas if wild and rng.random() < 0.2 else around)
                path.append(here)
            return KrakenEffect(start, tuple(path))
        case Creature.CHIMERA:
            copies = [
                c for c in state.creature_discard if c in IMPLEMENTED_EFFECTS - {Creature.CHIMERA}
            ]
            pick = rng.choice(copies) if copies else Creature.FATES
            if wild and rng.random() < 0.3:
                pick = rng.choice(sorted(IMPLEMENTED_EFFECTS - {Creature.CHIMERA}))
            return ChimeraEffect(pick, _random_effect(state, player, pick, rng, sloppy))
    return FatesEffect()


def _random_creature_action(
    state: GameState, player: int, god: God, rng: random.Random, sloppy: bool
) -> Action | None:
    """Acheter une créature dont l'effet est porté, ou remplacer (Zeus) ; sloppy : coups refusés."""
    if god is God.ZEUS and rng.random() < 0.4:
        slot = rng.randrange(3) if not (sloppy and rng.random() < 0.1) else rng.choice([3, 7])
        return ReplaceCreature(player, slot)
    slots = [i for i, c in enumerate(state.creature_track) if c in IMPLEMENTED_EFFECTS]
    if slots:
        slot = rng.choice(slots)
        creature = state.creature_track[slot]
        assert creature is not None
        return BuyCreature(player, slot, _random_effect(state, player, creature, rng, sloppy))
    if sloppy and rng.random() < 0.5:  # des paramètres qui ne sont pas ceux de la créature visée
        return BuyCreature(player, rng.randrange(0, 4), FatesEffect())
    return None


def _random_action(state: GameState, rng: random.Random, sloppy: bool, attempts: int) -> Action:
    """Un coup du tour d'actions : le plus souvent celui du dieu, sinon on termine le tour."""
    if state.battle is not None:
        return _random_battle_action(state, rng, sloppy)
    player, god = state.action_order[state.action_cursor]
    if god is God.APOLLO or attempts >= 4 or rng.random() < 0.3:
        return _random_end_turn(state, rng, sloppy)
    if sloppy and rng.random() < 0.05:  # un coup d'un autre dieu
        god = rng.choice(MAIN_GODS)
    if rng.random() < 0.15 and (bought := _random_creature_action(state, player, god, rng, sloppy)):
        return bought
    owned = owned_islands(state, player)
    if god is God.POSEIDON and (roll := rng.random()) < 0.8:
        if roll < 0.35:
            return _or_end_turn(
                state, _random_recruit_fleets(state, player, rng, sloppy), rng, sloppy
            )
        return _or_end_turn(state, _random_move_fleets(state, player, rng, sloppy), rng, sloppy)
    if god is God.ARES and (roll := rng.random()) < 0.8:
        if roll >= 0.35:
            return _or_end_turn(state, _random_move_troops(state, player, rng, sloppy), rng, sloppy)
        islands = [rng.choice(owned or [1]) for _ in range(rng.choice([1, 1, 2, 3, 4]))]
        if sloppy and rng.random() < 0.3:
            del islands[3:]
            islands.append(rng.randrange(0, 18))
        return RecruitTroops(player, tuple(islands))
    if god is God.ZEUS and rng.random() < 0.7:
        count = rng.choice([1, 1, 2]) if not (sloppy and rng.random() < 0.1) else rng.choice([0, 3])
        return RecruitPriests(player, count)
    if god is God.ATHENA and rng.random() < 0.5:
        return _random_philosophers(state, player, rng, sloppy)
    return _random_build(state, player, god, rng, sloppy)


def play(
    players: int,
    seed: int,
    cycles: int | None = None,
    setup: Callable[[GameState], GameState] | None = None,
) -> dict[str, Any]:
    """Une partie d'offrandes (`cycles=None`) ou de `cycles` cycles ; `setup` prépare l'état de
    départ (alors le C++ le charge depuis l'instantané au lieu d'appeler `new_game`)."""
    rng = RecordingRandom(seed)
    chooser = random.Random(seed * 1000 + players)
    state, events = new_game(load_map(players), rng)
    trace: dict[str, Any] = {"players": players, "seed": seed}
    if setup is not None:
        state, events = setup(state), []
        rng.draws = []  # les tirages de new_game ne sont pas rejoués : l'état vient de l'instantané
        trace["from_snapshot"] = True
    trace["initial"] = {
        "state": snapshot(state),
        "events": [event_data(e) for e in events],
        "legal": _legal(state),
    }
    trace["steps"] = []

    def running() -> bool:
        if cycles is None:
            return state.phase is Phase.OFFERINGS
        return state.phase is not Phase.FINISHED and state.cycle <= cycles

    failures = 0
    attempts = 0  # coups tentés pendant le tour d'actions en cours
    turn_key: tuple[int, int] | None = None
    while running():
        if state.phase is Phase.ACTIONS and turn_key != (state.cycle, state.action_cursor):
            turn_key, attempts = (state.cycle, state.action_cursor), 0
        if state.phase is Phase.OFFERINGS:
            action: Action = _random_bid(state, chooser)
            if failures > 25:  # garantit la fin de la phase
                action = PlaceBid(action.player, God.APOLLO, 0)
        else:
            action = _random_action(state, chooser, failures <= 25, attempts)
            attempts += 1
        try:
            state, events = _apply(state, action, rng)
        except IllegalAction:
            failures += 1
            trace["steps"].append({"action": to_data(action), "ok": False})
            continue
        failures = 0
        trace["steps"].append(
            {
                "action": to_data(action),
                "ok": True,
                "events": [event_data(e) for e in events],
                "state": snapshot(state),
                "legal": _legal(state),
            }
        )
    trace["draws"] = rng.draws
    trace["final_phase"] = state.phase.value
    return trace


def build() -> str:
    traces = [play(players, seed) for players, seed in SCENARIOS]
    return json.dumps(traces, sort_keys=True, separators=(",", ":")) + "\n"


# --- fonctions du cycle ---------------------------------------------------------------------
# Les offrandes ne couvrent que le premier cycle : on rejoue séparément `arrange_gods` (rotations
# des dieux d'un cycle à l'autre) et `refresh_creatures` (piste, défausse, remélange) sur des
# entrées variées, en attendant que le C++ sache jouer plusieurs cycles.


def _names(items: Any) -> list[str | None]:
    return [_name(i) for i in items]


def _arrange_cases() -> list[dict[str, Any]]:
    cases = []
    for players in (2, 3, 4, 5):
        for seed in range(3):
            rng = RecordingRandom(seed)
            visible: tuple[God, ...] = ()
            hidden: tuple[God, ...] = ()
            for cycle in range(1, 8):
                rng.draws = []
                now_visible, now_hidden = arrange_gods(cycle, players, visible, hidden, rng)
                cases.append(
                    {
                        "kind": "arrange_gods",
                        "players": players,
                        "cycle": cycle,
                        "previous_visible": _names(visible),
                        "previous_hidden": _names(hidden),
                        "draws": rng.draws,
                        "visible": _names(now_visible),
                        "hidden": _names(now_hidden),
                    }
                )
                visible, hidden = now_visible, now_hidden
    return cases


def _refresh_cases() -> list[dict[str, Any]]:
    cases = []
    chooser = random.Random(2024)
    board = load_map(5)
    base, _ = new_game(board, random.Random(0))
    for index in range(200):
        pool = list(ALL_CREATURES)
        chooser.shuffle(pool)
        track: list[Creature | None] = [
            pool.pop() if chooser.random() < 0.6 else None for _ in range(3)
        ]
        draw = tuple(pool[: chooser.choice((0, 0, 1, 2, 5, 14))])
        rest = [c for c in pool if c not in draw]
        discard = tuple(rest[: chooser.choice((0, 1, 2, 5, 14))])
        cycle = chooser.randrange(1, 7)
        state = replace(
            base,
            cycle=cycle,
            creature_track=tuple(track),
            creature_draw=draw,
            creature_discard=discard,
        )
        rng = RecordingRandom(index)
        after = refresh_creatures(state, rng)
        cases.append(
            {
                "kind": "refresh_creatures",
                "cycle": cycle,
                "track": _names(track),
                "draw": _names(draw),
                "discard": _names(discard),
                "draws": rng.draws,
                "after": {
                    "track": _names(after.creature_track),
                    "draw": _names(after.creature_draw),
                    "discard": _names(after.creature_discard),
                },
            }
        )
    return cases


# --- parties sur plusieurs cycles ------------------------------------------------------------


def _with_metropolises(
    counts: dict[int, int], gold: dict[int, int] | None = None, owned_only: bool = True
) -> Callable[[GameState], GameState]:
    """Préparation : `counts[joueur]` Métropoles sur ses îles (et `gold[joueur]` PO)."""

    def setup(state: GameState) -> GameState:
        buildings = dict(state.buildings)
        for player, count in counts.items():
            islands = [i for i, o in state.island_owner.items() if o == player]
            if not owned_only:  # une île neutre est conquise (partie à 2 joueurs)
                neutral = next(i for i, o in state.island_owner.items() if o == 0)
                state = replace(state, island_owner={**state.island_owner, neutral: player})
                islands.append(neutral)
            for island in islands[:count]:
                buildings[island] = with_metropolis(buildings[island])
        players = tuple(replace(p, gold=(gold or {}).get(p.id, p.gold)) for p in state.players)
        return replace(state, buildings=buildings, players=players)

    return setup


def _single_island(player: int) -> Callable[[GameState], GameState]:
    """Le joueur ne garde qu'une île : Apollon lui rapporte 4 PO."""

    def setup(state: GameState) -> GameState:
        keep = next(i for i, o in state.island_owner.items() if o == player)
        owners = {i: (o if o != player or i == keep else 0) for i, o in state.island_owner.items()}
        return replace(state, island_owner=owners)

    return setup


def _preplaced() -> Callable[[GameState], GameState]:
    """Une figurine par joueur (1 à 4) et le Kraken en mer : elles partent à tour de rôle."""

    def setup(state: GameState) -> GameState:
        placed = (
            Figurine(Creature.MINOTAUR, 1, 6),
            Figurine(Creature.MEDUSA, 2, 3),
            Figurine(Creature.CHIRON, 3, 1),
            Figurine(Creature.POLYPHEMUS, 4, 4),
        )
        in_play = {f.creature for f in placed}  # ces cartes ne sont plus dans le paquet
        return replace(
            state,
            figurines=placed,
            kraken=_cells(state.board.sea)[7],
            creature_track=tuple(None if c in in_play else c for c in state.creature_track),
            creature_draw=tuple(c for c in state.creature_draw if c not in in_play),
            creature_discard=tuple(c for c in state.creature_discard if c not in in_play),
        )

    return setup


def _stocked(
    missing: int, duplicates: bool = False, philosophers: int = 0, gold: int = 40
) -> Callable[[GameState], GameState]:
    """Chaque joueur a trois des quatre types de bâtiments (celui d'indice `missing + joueur`
    manque), `duplicates` ajoute un second Port ; de l'or et des Philosophes pour tester les
    Métropoles."""

    def setup(state: GameState) -> GameState:
        buildings = dict(state.buildings)
        players = []
        for p in state.players:
            kinds = [k for n, k in enumerate(BASIC_BUILDINGS) if n != (missing + p.id) % 4]
            if duplicates:
                kinds.append(Building.PORT)
            cells = [
                (i, s)
                for i in owned_islands(state, p.id)
                for s in range(len(buildings[i]))
                if buildings[i][s] is None
            ]
            for kind, (island, slot) in zip(kinds, cells, strict=False):
                buildings[island] = with_building(buildings[island], slot, kind)
            players.append(replace(p, gold=gold, philosophers=philosophers))
        return replace(state, buildings=buildings, players=tuple(players))

    return setup


# --- scénarios scriptés ------------------------------------------------------------------------
# Des coups précis joués depuis une position préparée : les cas limites que le hasard atteint
# rarement (limites d'unités, Métropoles ambiguës, troupes adverses...). Python reste la référence.


def _acting(
    order: list[tuple[int, God]],
    gold: int = 100,
    fix: Callable[[GameState], GameState] | None = None,
) -> Callable[[GameState], GameState]:
    """Phase d'actions avec cet ordre de jeu ; chaque joueur a `gold` PO ; `fix` retouche l'état."""

    def setup(state: GameState) -> GameState:
        players = tuple(replace(p, gold=gold) for p in state.players)
        state = replace(
            state,
            players=players,
            phase=Phase.ACTIONS,
            action_order=tuple(order),
            action_cursor=0,
            turn_order=(),
            bids={},
            apollo_order=(),
            displaced=None,
        )
        return fix(state) if fix else state

    return setup


Script = tuple[Callable[[GameState], GameState], Callable[[GameState], list[Action]]]


def _sea_next_to(state: GameState, player: int, count: int) -> list[Hex]:
    """`count` cases de mer libres, voisines d'une île du joueur."""
    mine = set(owned_islands(state, player))
    cells = sorted(
        (
            pos
            for pos in state.board.sea
            if pos not in state.fleets
            and any(state.board.land.get(n) in mine for n in pos.neighbors())
        ),
        key=lambda h: (h.x, h.y),
    )
    return cells[:count]


def _script_fleet_limit() -> tuple[
    Callable[[GameState], GameState], Callable[[GameState], list[Action]]
]:
    def fix(state: GameState) -> GameState:
        seas = _sea_next_to(state, 1, 3) + sorted(state.fleets, key=lambda h: (h.x, h.y))[:3]
        fleets = {pos: owner for pos, owner in state.fleets.items() if owner[0] != 1}
        fleets.update({pos: (1, 2) for pos in seas[:3]})  # 6 flottes
        return replace(state, fleets=fleets)

    def actions(state: GameState) -> list[Action]:
        seas = _sea_next_to(state, 1, 3)
        return [
            RecruitFleets(1, (seas[0], seas[1], seas[2])),  # 9 flottes : refusé
            RecruitFleets(1, (seas[0], seas[1])),  # 8 : accepté
            RecruitFleets(1, (seas[2],)),  # 9 : refusé
        ]

    return _acting([(1, God.POSEIDON), (2, God.ARES)], fix=fix), actions


def _script_troop_limit() -> tuple[
    Callable[[GameState], GameState], Callable[[GameState], list[Action]]
]:
    def fix(state: GameState) -> GameState:
        troops = {i: o for i, o in state.troops.items() if o[0] != 1}
        for island in owned_islands(state, 1)[:2]:
            troops[island] = (1, 3)  # 6 troupes
        return replace(state, troops=troops)

    def actions(state: GameState) -> list[Action]:
        a, b = owned_islands(state, 1)[:2]
        return [
            RecruitTroops(1, (a, a, b)),  # 9 : refusé
            RecruitTroops(1, (a, b)),  # 8 : accepté
            RecruitTroops(1, (b,)),  # 9 : refusé
        ]

    return _acting([(1, God.ARES), (2, God.ZEUS)], fix=fix), actions


def _script_priest_pool() -> tuple[
    Callable[[GameState], GameState], Callable[[GameState], list[Action]]
]:
    def fix(state: GameState) -> GameState:
        players = tuple(replace(p, priests=[0, 6, 6, 3, 0][p.id - 1]) for p in state.players)
        return replace(state, players=players)

    def actions(state: GameState) -> list[Action]:
        # il reste 1 Prêtre dans la réserve
        return [RecruitPriests(1, 2), RecruitPriests(1, 1), RecruitPriests(1, 1)]

    return _acting([(1, God.ZEUS), (2, God.POSEIDON)], fix=fix), actions


def _script_foreign_troops() -> tuple[
    Callable[[GameState], GameState], Callable[[GameState], list[Action]]
]:
    def fix(state: GameState) -> GameState:
        island = owned_islands(state, 1)[0]
        return replace(state, troops={**state.troops, island: (2, 1)})

    def actions(state: GameState) -> list[Action]:
        island = owned_islands(state, 1)[0]
        other = owned_islands(state, 1)[1]
        return [RecruitTroops(1, (island,)), RecruitTroops(1, (other,))]

    return _acting([(1, God.ARES), (2, God.ZEUS)], fix=fix), actions


def _with_buildings(state: GameState, layout: dict[tuple[int, int], Building | None]) -> GameState:
    """`layout` : (île, emplacement) -> bâtiment ; `None` pose une Métropole sur l'île."""
    buildings = dict(state.buildings)
    for (island, slot), kind in layout.items():
        if kind is None:
            buildings[island] = with_metropolis(buildings[island])
        else:
            buildings[island] = with_building(buildings[island], slot, kind)
    return replace(state, buildings=buildings)


def _owning(state: GameState, player: int, islands: list[int]) -> GameState:
    """Le joueur possède exactement ces îles (les autres redeviennent neutres)."""
    owners = {
        i: (player if i in islands else (0 if o == player else o))
        for i, o in state.island_owner.items()
    }
    return replace(state, island_owner=owners)


def _script_metropolis_taken() -> Script:
    """Joueur 4 : l'île 4 a déjà une Métropole, l'île 8 non. Athéna complète les 4 types."""
    port, fort, temple = Building.PORT, Building.FORTRESS, Building.TEMPLE

    def fix(state: GameState) -> GameState:
        state = _owning(state, 4, [4, 5, 8])
        return _with_buildings(state, {(4, 0): None, (4, 2): port, (4, 3): fort, (5, 0): temple})

    def actions(state: GameState) -> list[Action]:
        every = ((4, 2), (4, 3), (5, 0), (5, 1))
        return [
            Build(4, 5, 1, 4),  # l'île 4 a une Métropole et l'île 8 est libre : refusé
            Build(4, 5, 1, 4, every),  # idem avec les retraits indiqués
            Build(4, 5, 1, None),  # 4 types réunis : où poser la Métropole ?
            Build(4, 5, 1, 1),  # l'île 1 n'est pas au joueur
            Build(4, 5, 1, 8),  # accepté
            Build(4, 5, 1, 8, every),  # plus de Métropole à créer : rien à retirer
        ]

    return _acting([(4, God.ATHENA), (2, God.ZEUS)], fix=fix), actions


def _script_metropolis_overwrite() -> Script:
    """Toutes les îles du joueur ont déjà une Métropole : la nouvelle écrase l'ancienne."""
    port, fort, temple = Building.PORT, Building.FORTRESS, Building.TEMPLE

    def fix(state: GameState) -> GameState:
        state = _owning(state, 4, [4, 11])
        return _with_buildings(
            state, {(4, 0): None, (4, 2): port, (4, 3): fort, (11, 0): None, (11, 2): temple}
        )

    def actions(state: GameState) -> list[Action]:
        return [
            Build(4, 11, 1, 4),  # emplacement 1 bloqué par la Métropole
            Build(4, 11, 3, 4),  # accepté : rien ne change côté Métropoles
        ]

    return _acting([(4, God.ATHENA), (2, God.ZEUS)], fix=fix), actions


def _script_creature_buy(temples: int) -> Script:
    """La piste (Parques, Sirène, Parques) : prix des cases, réduction de Temple, refus."""

    def fix(state: GameState) -> GameState:
        cells = [(6, 0), (6, 1), (6, 2), (7, 0), (7, 1)]
        layout: dict[tuple[int, int], Building | None] = {
            cell: Building.TEMPLE for cell in cells[:temples]
        }
        state = _with_buildings(state, layout)
        track = (Creature.FATES, Creature.SIREN, Creature.FATES)
        return replace(state, creature_track=track, creature_discard=(Creature.GIANT,))

    def actions(state: GameState) -> list[Action]:
        fates = FatesEffect()
        return [
            BuyCreature(1, 1, fates),  # c'est la Sirène : paramètres refusés
            BuyCreature(1, 3, fates),  # case inconnue
            BuyCreature(2, 0, fates),  # ce n'est pas au joueur 2
            BuyCreature(1, 0, fates),  # accepté : 4 PO moins les Temples
            BuyCreature(1, 0, fates),  # la case est vide
            BuyCreature(1, 2, fates),  # accepté : 2 PO, au moins 1 PO
        ]

    return _acting([(1, God.ATHENA), (2, God.ZEUS)], fix=fix), actions


def _script_creature_apollo_and_poor() -> Script:
    def fix(state: GameState) -> GameState:
        track = (Creature.FATES, Creature.FATES, Creature.FATES)
        return replace(state, creature_track=track)

    def actions(state: GameState) -> list[Action]:
        return [BuyCreature(1, 0, FatesEffect())]

    return _acting([(1, God.APOLLO), (2, God.ZEUS)], fix=fix), actions


def _script_creature_gold(gold: int) -> Script:
    def fix(state: GameState) -> GameState:
        return replace(state, creature_track=(Creature.FATES, Creature.FATES, Creature.FATES))

    def actions(state: GameState) -> list[Action]:
        return [BuyCreature(1, 0, FatesEffect()), BuyCreature(1, 1, FatesEffect())]

    return _acting([(1, God.ARES), (2, God.ZEUS)], gold=gold, fix=fix), actions


def _script_replace(gold: int, draw: int) -> Script:
    """Zeus remplace des créatures : la pioche d'abord, puis la défausse remélangée."""

    def fix(state: GameState) -> GameState:
        track = (Creature.SIREN, Creature.PEGASUS, Creature.GIANT)
        pool = (Creature.CYCLOPS, Creature.SPHINX, Creature.SYLPH)
        return replace(
            state,
            creature_track=track,
            creature_draw=pool[:draw],
            creature_discard=(Creature.HARPY, Creature.GRIFFIN),
        )

    def actions(state: GameState) -> list[Action]:
        return [
            ReplaceCreature(2, 0),  # ce n'est pas au joueur 2
            ReplaceCreature(1, 3),  # case inconnue
            ReplaceCreature(1, 0),
            ReplaceCreature(1, 1),
            ReplaceCreature(1, 2),
            ReplaceCreature(1, 0),
            ReplaceCreature(1, 1),
        ]

    return _acting([(1, God.ZEUS), (2, God.ARES)], gold=gold, fix=fix), actions


def _stocked_track(
    creature: Creature, extra: Callable[[GameState], GameState] | None = None
) -> Callable[[GameState], GameState]:
    """La piste ne montre que `creature` (trois fois) ; `extra` prépare le plateau."""

    def fix(state: GameState) -> GameState:
        state = replace(state, creature_track=(creature, creature, creature), creature_discard=())
        return extra(state) if extra else state

    return fix


def _script_siren(full_reserve: bool) -> Script:
    """La Sirène prend une flotte adverse isolée ; réserve vide : en reprendre une ailleurs."""
    a, b, c, d, e, f = _sea_cells()[::9][:6]

    def fix(state: GameState) -> GameState:
        mine = {c: (1, 4), d: (1, 3), f: (1, 1)} if full_reserve else {c: (1, 2), f: (1, 1)}
        return replace(state, fleets={a: (2, 1), b: (2, 2), e: (3, 1), **mine})

    def actions(state: GameState) -> list[Action]:
        far = _cells(state.board.land)[0]
        off = Hex(40, 40)
        return [
            BuyCreature(1, 0, SirenEffect(b)),  # deux flottes : pas isolée
            BuyCreature(1, 0, SirenEffect(c)),  # sa propre flotte
            BuyCreature(1, 0, SirenEffect(f, c)),  # sa propre flotte isolée
            BuyCreature(1, 0, SirenEffect(Hex(c.x, c.y + 1))),  # une case vide
            BuyCreature(1, 0, SirenEffect(off)),  # hors plateau
            BuyCreature(1, 0, SirenEffect(a, c)),  # (réserve pleine : accepté, sinon refusé)
            BuyCreature(1, 1, SirenEffect(e, far)),  # une terre
            BuyCreature(1, 1, SirenEffect(e, a)),  # la flotte tout juste gagnée (réserve pleine)
            BuyCreature(1, 0, SirenEffect(e)),  # sans rien reprendre (réserve non pleine)
            BuyCreature(1, 2, SirenEffect(e, e)),  # reprendre la cible elle-même
            BuyCreature(1, 2, SirenEffect(d, Hex(c.x, c.y + 1))),  # reprendre une case vide
            BuyCreature(1, 2, SirenEffect(a)),  # devenue sa propre flotte
        ]

    return _acting(
        [(1, God.ARES), (2, God.ZEUS)], fix=_chain(fix, _stocked_track(Creature.SIREN))
    ), actions


def _sea_cells() -> list[Hex]:
    return sorted(load_map(5).sea, key=lambda h: (h.x, h.y))


def _chain(
    first: Callable[[GameState], GameState], second: Callable[[GameState], GameState]
) -> Callable[[GameState], GameState]:
    return lambda state: second(first(state))


def _script_pegasus() -> Script:
    """Troupes volantes : prise d'une île neutre, refus, dernière île, combat."""

    def fix(state: GameState) -> GameState:
        state = _single_island(2)(state)
        troops = dict(state.troops)
        troops[6] = (1, 5)
        troops[7] = (1, 2)
        return replace(state, troops=troops)

    def actions(state: GameState) -> list[Action]:
        lone = next(i for i, o in state.island_owner.items() if o == 2)
        ennemy = next(i for i, o in state.island_owner.items() if o == 3)
        neutral = next(i for i, o in state.island_owner.items() if o == 0)
        return [
            BuyCreature(1, 0, PegasusEffect(6, 6, 1)),  # même île
            BuyCreature(1, 0, PegasusEffect(6, 99, 1)),  # île inconnue
            BuyCreature(1, 0, PegasusEffect(6, 0, 1)),  # île 0
            BuyCreature(1, 0, PegasusEffect(neutral, 6, 1)),  # aucune troupe au départ
            BuyCreature(1, 0, PegasusEffect(3, 6, 1)),  # troupes d'un autre joueur
            BuyCreature(1, 0, PegasusEffect(6, 7, 9)),  # trop de troupes
            BuyCreature(1, 0, PegasusEffect(6, 7, 0)),  # aucune troupe
            BuyCreature(1, 0, PegasusEffect(6, lone, 2)),  # la dernière île de l'adversaire
            BuyCreature(1, 0, PegasusEffect(6, neutral, 2)),  # île neutre prise sans combat
            BuyCreature(1, 1, PegasusEffect(7, 6, 2)),  # tout l'effectif, île à soi
            BuyCreature(1, 2, PegasusEffect(6, ennemy, 4)),  # combat
        ]

    return _acting(
        [(1, God.ARES), (2, God.ZEUS)], fix=_chain(fix, _stocked_track(Creature.PEGASUS))
    ), actions


def _script_giant() -> Script:
    def fix(state: GameState) -> GameState:
        state = _with_buildings(
            state, {(6, 0): Building.PORT, (6, 1): Building.FORTRESS, (3, 0): Building.TEMPLE}
        )
        buildings = dict(state.buildings)
        buildings[7] = with_metropolis(buildings[7])
        return replace(state, buildings=buildings)

    def actions(state: GameState) -> list[Action]:
        return [
            BuyCreature(1, 0, GiantEffect(7, 0)),  # une Métropole
            BuyCreature(1, 0, GiantEffect(7, 1)),  # l'autre moitié de la Métropole : vide
            BuyCreature(1, 0, GiantEffect(6, 2)),  # emplacement libre
            BuyCreature(1, 0, GiantEffect(6, 5)),  # emplacement inexistant
            BuyCreature(1, 0, GiantEffect(99, 0)),  # île inconnue
            BuyCreature(1, 0, GiantEffect(0, 0)),  # île 0
            BuyCreature(1, 0, GiantEffect(3, 0)),  # chez l'adversaire : accepté
            BuyCreature(1, 1, GiantEffect(6, 0)),  # chez soi : accepté
            BuyCreature(1, 2, GiantEffect(6, 0)),  # déjà détruit
        ]

    return _acting(
        [(1, God.ARES), (2, God.ZEUS)], fix=_chain(fix, _stocked_track(Creature.GIANT))
    ), actions


def _script_cyclops(complete: bool) -> Script:
    """Le Cyclope remplace un bâtiment ; réunir les 4 types fait une Métropole."""

    def fix(state: GameState) -> GameState:
        state = _stocked(0, duplicates=complete)(state)
        state = _with_buildings(state, {(3, 0): Building.FORTRESS})  # chez un adversaire
        return replace(state, players=tuple(replace(p, gold=100) for p in state.players))

    def actions(state: GameState) -> list[Action]:
        mine = owned_islands(state, 1)
        sites = [
            (i, s, b)
            for i in mine
            for s, b in enumerate(state.buildings[i])
            if b is not None and b is not Building.METROPOLIS
        ]
        present = {b for _, _, b in sites}
        missing = next(k for k in BASIC_BUILDINGS if k not in present)
        island, slot, kind = sites[-1]
        free = next((i, s) for i in mine for s, b in enumerate(state.buildings[i]) if b is None)
        return [
            BuyCreature(1, 0, CyclopsEffect(free[0], free[1], missing, None)),  # rien à remplacer
            BuyCreature(1, 0, CyclopsEffect(3, 0, Building.PORT, None)),  # l'île d'un autre
            BuyCreature(1, 0, CyclopsEffect(island, slot, kind, None)),  # le même bâtiment
            BuyCreature(
                1, 0, CyclopsEffect(island, slot, Building.METROPOLIS, None)
            ),  # pas une Métropole
            BuyCreature(1, 0, CyclopsEffect(island, 9, missing, None)),  # emplacement inexistant
            BuyCreature(
                1, 0, CyclopsEffect(island, slot, missing, None)
            ),  # réunit les 4 types : où la Métropole ?
            BuyCreature(
                1, 0, CyclopsEffect(island, slot, missing, 3)
            ),  # une île qui n'est pas au joueur
            BuyCreature(
                1, 0, CyclopsEffect(island, slot, missing, island, ((island, slot),) * 4)
            ),  # retraits faux
            BuyCreature(1, 0, CyclopsEffect(island, slot, missing, mine[-1])),
            BuyCreature(
                1, 0, CyclopsEffect(island, slot, kind, None)
            ),  # déjà remplacé : le même type
        ]

    return _acting(
        [(1, God.ARES), (2, God.ZEUS)], fix=_chain(fix, _stocked_track(Creature.CYCLOPS))
    ), actions


def _script_cyclops_metropolis() -> Script:
    def fix(state: GameState) -> GameState:
        buildings = dict(state.buildings)
        buildings[6] = with_metropolis(buildings[6])
        return replace(state, buildings=buildings)

    def actions(state: GameState) -> list[Action]:
        return [
            BuyCreature(1, 0, CyclopsEffect(6, 0, Building.PORT, None)),  # une Métropole
            BuyCreature(1, 0, CyclopsEffect(6, 1, Building.PORT, None)),  # moitié de Métropole
        ]

    return (
        _acting([(1, God.ARES), (2, God.ZEUS)], fix=_chain(fix, _stocked_track(Creature.CYCLOPS))),
        actions,
    )


def _script_sphinx() -> Script:
    a, b, c = _sea_cells()[::11][:3]

    def fix(state: GameState) -> GameState:
        players = list(state.players)
        players[0] = replace(players[0], priests=2, philosophers=1, gold=20)
        fleets = {a: (1, 2), b: (1, 1), c: (2, 1)}
        troops = {**state.troops, 6: (1, 3), 7: (1, 1)}
        return replace(state, players=tuple(players), fleets=fleets, troops=troops)

    def actions(state: GameState) -> list[Action]:
        return [
            BuyCreature(1, 0, SphinxEffect()),  # rien à revendre
            BuyCreature(1, 0, SphinxEffect((a, a, a))),  # plus de flottes qu'il n'y en a
            BuyCreature(1, 0, SphinxEffect((c,))),  # flotte adverse
            BuyCreature(1, 0, SphinxEffect((Hex(a.x, a.y + 1),))),  # case vide
            BuyCreature(1, 0, SphinxEffect(troops=(6, 6, 6, 6))),  # plus de troupes qu'il n'y en a
            BuyCreature(1, 0, SphinxEffect(troops=(3,))),  # troupes d'un autre
            BuyCreature(1, 0, SphinxEffect(priests=3)),  # trop de Prêtres
            BuyCreature(1, 0, SphinxEffect(philosophers=2)),  # trop de Philosophes
            BuyCreature(1, 0, SphinxEffect((a, b), (6, 7), 1, 1)),  # accepté
            BuyCreature(1, 1, SphinxEffect((a,), (6, 6), 1)),  # accepté
            BuyCreature(1, 2, SphinxEffect(priests=1)),  # plus de Prêtre
        ]

    return _acting(
        [(1, God.ARES), (2, God.ZEUS)], fix=_chain(fix, _stocked_track(Creature.SPHINX))
    ), actions


def _script_harpy() -> Script:
    def fix(state: GameState) -> GameState:
        return replace(state, troops={**state.troops, 3: (2, 2), 6: (1, 2)})

    def actions(state: GameState) -> list[Action]:
        return [
            BuyCreature(1, 0, HarpyEffect(6)),  # ses propres troupes
            BuyCreature(1, 0, HarpyEffect(5)),  # île vide
            BuyCreature(1, 0, HarpyEffect(99)),  # île inconnue
            BuyCreature(1, 0, HarpyEffect(3)),  # 2 troupes -> 1
            BuyCreature(1, 1, HarpyEffect(3)),  # 1 -> 0
            BuyCreature(1, 2, HarpyEffect(3)),  # plus personne
        ]

    return _acting(
        [(1, God.ARES), (2, God.ZEUS)], fix=_chain(fix, _stocked_track(Creature.HARPY))
    ), actions


def _script_griffin() -> Script:
    def fix(state: GameState) -> GameState:
        players = list(state.players)
        players[1] = replace(players[1], gold=11)
        players[2] = replace(players[2], gold=0)
        return replace(state, players=tuple(players))

    def actions(state: GameState) -> list[Action]:
        return [
            BuyCreature(1, 0, GriffinEffect(1)),  # soi-même
            BuyCreature(1, 0, GriffinEffect(0)),
            BuyCreature(1, 0, GriffinEffect(9)),
            BuyCreature(1, 0, GriffinEffect(2)),  # 11 PO : on prend 5
            BuyCreature(1, 1, GriffinEffect(3)),  # 0 PO : on ne prend rien
            BuyCreature(1, 2, GriffinEffect(2)),  # 6 PO : on prend 3
        ]

    return _acting(
        [(1, God.ARES), (2, God.ZEUS)], fix=_chain(fix, _stocked_track(Creature.GRIFFIN))
    ), actions


def _script_satyr(owned_all: bool = False) -> Script:
    """Le Satyre vole des Philosophes ; le 4e devient une Métropole."""

    def fix(state: GameState) -> GameState:
        players = list(state.players)
        players[0] = replace(players[0], philosophers=3, gold=40)
        players[1] = replace(players[1], philosophers=3)
        players[2] = replace(players[2], philosophers=0)
        buildings = dict(state.buildings)
        buildings[6] = with_metropolis(buildings[6])
        if owned_all:
            buildings[7] = with_metropolis(buildings[7])
        return replace(state, players=tuple(players), buildings=buildings)

    def actions(state: GameState) -> list[Action]:
        return [
            BuyCreature(1, 0, SatyrEffect(3)),  # aucun Philosophe chez le joueur 3
            BuyCreature(1, 0, SatyrEffect(1)),  # soi-même
            BuyCreature(1, 0, SatyrEffect(2)),  # le 4e : où la Métropole ?
            BuyCreature(1, 0, SatyrEffect(2, 3)),  # une île qui n'est pas au joueur
            BuyCreature(1, 0, SatyrEffect(2, 6)),  # île qui a déjà une Métropole (sauf si toutes)
            BuyCreature(1, 0, SatyrEffect(2, 7)),  # accepté
            BuyCreature(1, 1, SatyrEffect(2, 7)),  # 1 Philosophe seulement : pas de Métropole
            BuyCreature(1, 1, SatyrEffect(2)),  # accepté
        ]

    return _acting(
        [(1, God.ARES), (2, God.ZEUS)], fix=_chain(fix, _stocked_track(Creature.SATYR))
    ), actions


def _script_dryad() -> Script:
    def fix(state: GameState) -> GameState:
        players = list(state.players)
        players[1] = replace(players[1], priests=1)
        players[2] = replace(players[2], priests=0)
        return replace(state, players=tuple(players))

    def actions(state: GameState) -> list[Action]:
        return [
            BuyCreature(1, 0, DryadEffect(1)),
            BuyCreature(1, 0, DryadEffect(0)),
            BuyCreature(1, 0, DryadEffect(9)),
            BuyCreature(1, 0, DryadEffect(3)),  # aucun Prêtre
            BuyCreature(1, 0, DryadEffect(2)),  # accepté
            BuyCreature(1, 1, DryadEffect(2)),  # plus de Prêtre
        ]

    return _acting(
        [(1, God.ARES), (2, God.ZEUS)], fix=_chain(fix, _stocked_track(Creature.DRYAD))
    ), actions


def _script_sylph() -> Script:
    """Sylphe : plusieurs déplacements, ramassage et dépôt, 10 cases, combat à la fin."""

    def chain_of(state: GameState) -> list[Hex]:
        return _free_chain(replace(state, fleets={}), 1, 12)

    def fix(state: GameState) -> GameState:
        c = chain_of(state)  # seules ces flottes restent : aucune autre sur le chemin
        return replace(state, fleets={c[0]: (1, 3), c[4]: (1, 2), c[9]: (2, 1)})

    def actions(state: GameState) -> list[Action]:
        c = chain_of(state)

        def move(origin: Hex, count: int, *steps: FleetStep) -> MoveFleets:
            return MoveFleets(1, origin, count, steps)

        def step(cells: list[Hex], pickup: int = 0, drop: int = 0) -> list[FleetStep]:
            return [FleetStep(h, pickup, drop) for h in cells]

        far = FleetStep(c[11])
        return [
            BuyCreature(1, 0, SylphEffect(())),  # aucun déplacement
            BuyCreature(1, 0, SylphEffect((move(c[0], 1),))),  # un déplacement sans case
            BuyCreature(1, 0, SylphEffect((move(c[0], 1, far),))),  # case non voisine
            BuyCreature(1, 0, SylphEffect((move(c[0], 9, FleetStep(c[1])),))),  # trop de flottes
            BuyCreature(1, 0, SylphEffect((move(c[1], 1, FleetStep(c[2])),))),  # rien à l'origine
            BuyCreature(
                1, 0, SylphEffect((move(c[4], 1, *step(c[5:10])), move(c[0], 1, FleetStep(c[1]))))
            ),  # le combat clôt le déplacement : rien après
            BuyCreature(  # trois déplacements, 8 cases : ramasse, laisse, repart
                1,
                0,
                SylphEffect(
                    (
                        move(c[0], 2, *step(c[1:4])),
                        move(c[3], 2, FleetStep(c[4], pickup=2), *step(c[5:7])),
                        move(c[6], 4, FleetStep(c[7], drop=1), FleetStep(c[8])),
                    )
                ),
            ),
            BuyCreature(1, 1, SylphEffect((move(c[0], 2, *step(c[1:4])),))),  # il n'en reste qu'une
            BuyCreature(  # 10 cases en un seul déplacement, en repassant sur ses pas
                1,
                1,
                SylphEffect((move(c[8], 3, *step([*c[7::-1], c[1], c[2]])),)),
            ),
            BuyCreature(1, 2, SylphEffect((move(c[2], 1, *step(c[3:10])),))),  # combat
        ]

    return (
        _acting(
            [(1, God.POSEIDON), (2, God.ARES)], fix=_chain(fix, _stocked_track(Creature.SYLPH))
        ),
        actions,
    )


def _script_chimera(copy: Creature) -> Script:
    """La Chimère copie une carte de la défausse, puis tout est remélangé."""
    others = (Creature.DRYAD, Creature.GRIFFIN)

    def fix(state: GameState) -> GameState:
        state = _stocked_track(Creature.CHIMERA)(state)
        state = replace(
            state,
            creature_draw=(Creature.SATYR, Creature.HARPY),
            creature_discard=(others[0], copy, others[1]),
        )
        chain = _free_chain(replace(state, fleets={}), 1, 4)
        fleets = {chain[0]: (1, 2), chain[2]: (2, 1)}
        buildings = dict(state.buildings)
        buildings[6] = with_building(buildings[6], 0, Building.PORT)
        troops = {**state.troops, 6: (1, 4)}
        return replace(state, fleets=fleets, buildings=buildings, troops=troops)

    def effects(state: GameState) -> tuple[Effect, Effect]:
        chain = _free_chain(replace(state, fleets={}), 1, 4)
        match copy:
            case Creature.GIANT:
                return GiantEffect(6, 2), GiantEffect(6, 0)  # emplacement vide, puis le Port
            case Creature.SIREN:
                return SirenEffect(chain[0]), SirenEffect(chain[2])  # sa flotte, puis l'adverse
            case Creature.SYLPH:
                leg = MoveFleets(1, chain[0], 1, (FleetStep(chain[1]),))
                return SylphEffect(()), SylphEffect((leg,))
            case Creature.PEGASUS:
                return PegasusEffect(6, 6, 1), PegasusEffect(6, 1, 3)  # même île, puis un combat
            case _:
                return FatesEffect(), FatesEffect()

    def actions(state: GameState) -> list[Action]:
        bad, good = effects(state)
        return [
            BuyCreature(1, 0, ChimeraEffect(Creature.CHIMERA, FatesEffect())),  # pas elle-même
            BuyCreature(
                1, 0, ChimeraEffect(Creature.HARPY, HarpyEffect(1))
            ),  # pas dans la défausse
            BuyCreature(1, 0, ChimeraEffect(copy, GriffinEffect(2))),  # autres paramètres
            *([BuyCreature(1, 0, ChimeraEffect(copy, bad))] if bad != good else []),
            BuyCreature(1, 0, ChimeraEffect(copy, good)),  # accepté : tout est remélangé
            BuyCreature(1, 1, ChimeraEffect(copy, good)),  # la défausse est vide
        ]

    return _acting([(1, God.POSEIDON), (2, God.ARES)], fix=fix), actions


def _figurines(*figurines: Figurine) -> Callable[[GameState], GameState]:
    return lambda state: replace(state, figurines=tuple(figurines))


def _script_figurines() -> Script:
    """Minotaure, Méduse, Chiron : pose, clash, refus ; la figurine de Zeus part à son tour."""

    def fix(state: GameState) -> GameState:
        track = (Creature.MINOTAUR, Creature.MEDUSA, Creature.CHIRON)
        medusa = Figurine(Creature.MEDUSA, 2, 3)
        return replace(state, creature_track=track, figurines=(medusa,), creature_discard=())

    def actions(state: GameState) -> list[Action]:
        return [
            BuyCreature(1, 0, FigurineEffect(Creature.MEDUSA, 6)),  # ce n'est pas le Minotaure
            BuyCreature(1, 0, FigurineEffect(Creature.MINOTAUR, 0)),  # île 0
            BuyCreature(1, 0, FigurineEffect(Creature.MINOTAUR, 99)),  # île inconnue
            BuyCreature(1, 0, FigurineEffect(Creature.MINOTAUR, 6)),  # posé
            BuyCreature(
                1, 1, FigurineEffect(Creature.MEDUSA, 6)
            ),  # clash : les deux sont défaussées
            BuyCreature(1, 2, FigurineEffect(Creature.CHIRON, 3)),  # clash avec la Méduse de 2
            EndTurn(1),
            EndTurn(2),
        ]

    return _acting([(1, God.ARES), (2, God.ZEUS)], fix=fix), actions


def _script_figurine_release() -> Script:
    """Au début de son tour, un joueur reprend ses figurines (cartes défaussées)."""

    def fix(state: GameState) -> GameState:
        placed = (
            Figurine(Creature.MEDUSA, 2, 3),
            Figurine(Creature.CHIRON, 1, 6),
            Figurine(Creature.MINOTAUR, 2, 11),
            Figurine(Creature.POLYPHEMUS, 3, 1),
        )
        return replace(state, figurines=placed, creature_discard=(Creature.GRIFFIN,))

    def actions(state: GameState) -> list[Action]:
        return [EndTurn(1), EndTurn(2), EndTurn(3)]

    return _acting([(1, God.ARES), (2, God.ZEUS), (3, God.ATHENA)], fix=fix), actions


def _script_chiron() -> Script:
    """Chiron protège son île de Géant, Harpie et Pégase."""

    def fix(state: GameState) -> GameState:
        state = _with_buildings(state, {(3, 0): Building.PORT, (11, 0): Building.FORTRESS})
        state = _stocked_track(Creature.GIANT)(state)
        troops = {**state.troops, 3: (2, 2), 6: (1, 5)}
        return replace(state, troops=troops, figurines=(Figurine(Creature.CHIRON, 2, 3),))

    def actions(state: GameState) -> list[Action]:
        return [
            BuyCreature(1, 0, GiantEffect(3, 0)),  # protégée
            BuyCreature(1, 0, GiantEffect(11, 0)),  # accepté
        ]

    return _acting([(1, God.ARES), (2, God.ZEUS)], fix=fix), actions


def _script_chiron_others(creature: Creature) -> Script:
    def fix(state: GameState) -> GameState:
        troops = {**state.troops, 3: (2, 2), 11: (2, 2), 6: (1, 5)}
        state = replace(state, troops=troops, figurines=(Figurine(Creature.CHIRON, 2, 3),))
        return _stocked_track(creature)(state)

    def actions(state: GameState) -> list[Action]:
        if creature is Creature.HARPY:
            return [BuyCreature(1, 0, HarpyEffect(3)), BuyCreature(1, 0, HarpyEffect(11))]
        return [
            BuyCreature(1, 0, PegasusEffect(6, 3, 2)),  # protégée
            BuyCreature(1, 0, PegasusEffect(6, 5, 2)),  # île neutre : accepté
        ]

    return _acting([(1, God.ARES), (2, God.ZEUS)], fix=fix), actions


def _script_medusa_troops() -> Script:
    """Les troupes d'une île habitée par la Méduse ne bougent pas."""

    def fix(state: GameState) -> GameState:
        troops = {**state.troops, 6: (1, 3), 7: (1, 3)}
        state = replace(state, troops=troops, figurines=(Figurine(Creature.MEDUSA, 2, 6),))
        return _stocked_track(Creature.PEGASUS)(state)

    def actions(state: GameState) -> list[Action]:
        return [
            BuyCreature(1, 0, PegasusEffect(6, 5, 1)),  # immobilisées
            BuyCreature(1, 0, PegasusEffect(7, 5, 1)),  # accepté
        ]

    return _acting([(1, God.ARES), (2, God.ZEUS)], fix=fix), actions


def _shore_site(state: GameState, island: int) -> tuple[list[Hex], Hex]:
    """Le rivage de `island`, et une case du rivage qui a des voisines de mer hors rivage."""
    shore = _cells(
        {c for t in state.board.islands[island].tiles for c in t.neighbors()} & state.board.sea
    )
    pick = next(
        c for c in shore if any(n in state.board.sea and n not in shore for n in c.neighbors())
    )
    return shore, pick


def _script_polyphemus(boxed: bool, kraken: bool) -> Script:
    """Polyphème repousse les flottes du rivage ; une flotte cernée est détruite."""
    island = 4

    def fix(state: GameState) -> GameState:
        shore, pick = _shore_site(state, island)
        fleets = {c: (2, 1) for c in shore[:2]}
        fleets[pick] = (2, 2)
        around = [n for n in _cells(pick.neighbors()) if n in state.board.sea and n not in shore]
        if boxed:  # toutes les voisines libres sont à des adversaires : aucun déplacement possible
            for n in around:
                fleets[n] = (3, 1)
        state = replace(state, fleets=fleets)
        if kraken:
            state = replace(state, kraken=around[0] if around else None)
        return _stocked_track(Creature.POLYPHEMUS)(state)

    def actions(state: GameState) -> list[Action]:
        shore, pick = _shore_site(state, island)
        shore_set = set(shore)
        occupied = [c for c in shore if c in state.fleets]

        def destination(cell: Hex) -> Hex | None:
            owner = state.fleets[cell][0]
            outside = [
                n
                for n in _cells(cell.neighbors())
                if n in state.board.sea
                and n not in shore_set
                and n != state.kraken
                and state.fleets.get(n, (owner, 0))[0] == owner
            ]
            return outside[-1] if outside else None

        good = tuple((c, destination(c)) for c in occupied)
        along = tuple(  # repousser le long du rivage : encore interdit
            (c, next((n for n in _cells(c.neighbors()) if n in shore_set and n != c), None))
            for c in occupied
        )
        return [
            BuyCreature(1, 0, PolyphemusEffect(0)),  # île inconnue
            BuyCreature(1, 0, PolyphemusEffect(island)),  # il faut repousser les flottes
            BuyCreature(1, 0, PolyphemusEffect(island, good[:1])),  # pas toutes
            BuyCreature(1, 0, PolyphemusEffect(island, (good[0], good[0], *good[1:]))),  # doublon
            BuyCreature(
                1, 0, PolyphemusEffect(island, tuple((c, None) for c, _ in good))
            ),  # détruire
            BuyCreature(
                1, 0, PolyphemusEffect(island, tuple((c, c) for c, _ in good))
            ),  # sur place
            BuyCreature(1, 0, PolyphemusEffect(island, along)),
            BuyCreature(1, 0, PolyphemusEffect(island, good)),
            BuyCreature(1, 1, PolyphemusEffect(island, good[:1])),  # annulé : rien à repousser
            BuyCreature(1, 1, PolyphemusEffect(island, ())),  # annulé : déjà une figurine ici
            BuyCreature(1, 2, PolyphemusEffect(5, ())),
        ]

    return _acting([(1, God.ARES), (2, God.ZEUS)], fix=fix), actions


def _script_kraken(gold: int) -> Script:
    """Le Kraken détruit les flottes sur son chemin, coûte 1 PO par case d'avance."""

    def chain_of(state: GameState) -> list[Hex]:
        return _free_chain(replace(state, fleets={}), 1, 6)

    def fix(state: GameState) -> GameState:
        c = chain_of(state)
        fleets = {c[1]: (1, 2), c[2]: (2, 1), c[4]: (3, 3)}
        return replace(_stocked_track(Creature.KRAKEN)(state), fleets=fleets)

    def actions(state: GameState) -> list[Action]:
        c = chain_of(state)
        land = _cells(state.board.land)[0]
        return [
            BuyCreature(1, 0, KrakenEffect(land)),  # pas de la mer
            BuyCreature(1, 0, KrakenEffect(c[0], (c[2],))),  # case non voisine
            BuyCreature(1, 0, KrakenEffect(c[0], (c[1], land))),  # sort de la mer
            BuyCreature(1, 0, KrakenEffect(c[1], (c[2], c[3], c[4], c[5]))),  # cher
            BuyCreature(1, 0, KrakenEffect(c[1], (c[2], c[3], c[2]))),  # revient sur ses pas
            BuyCreature(1, 0, KrakenEffect(c[1], (c[2],))),  # détruit aussi la case de départ
            BuyCreature(1, 1, KrakenEffect(c[3], (c[4],))),
            BuyCreature(1, 2, KrakenEffect(c[0])),  # sans avancer : gratuit
        ]

    return _acting([(1, God.ARES), (2, God.ZEUS)], gold=gold, fix=fix), actions


def _forbidden_site(state: GameState) -> tuple[int, Hex, Hex, Hex, Hex]:
    """(île de Polyphème, case du Kraken, départ, case du rivage, arrivée) pour le joueur 1 : le
    Kraken et le rivage sont voisins du départ, le Kraken est près d'une île du joueur."""
    mine = set(owned_islands(state, 1))
    land = state.board.land
    for island in sorted(mine):
        shore = {
            c for t in state.board.islands[island].tiles for c in t.neighbors()
        } & state.board.sea
        for k in _cells(state.board.sea):
            if k in shore or not any(land.get(n) in mine for n in k.neighbors()):
                continue
            for x0 in _cells(n for n in k.neighbors() if n in state.board.sea and n not in shore):
                for edge in _cells(n for n in x0.neighbors() if n in shore):
                    for x2 in _cells(n for n in edge.neighbors() if n in state.board.sea):
                        if x2 not in shore and x2 not in (x0, k):
                            return island, k, x0, edge, x2
    raise AssertionError("pas de site")


def _script_forbidden_seas() -> Script:
    """Aucune flotte ne s'arrête sur le Kraken ni sur le rivage de Polyphème."""

    def fix(state: GameState) -> GameState:
        island, k, x0, _, _ = _forbidden_site(replace(state, fleets={}))
        placed = Figurine(Creature.POLYPHEMUS, 2, island)
        return replace(state, fleets={x0: (1, 3)}, kraken=k, figurines=(placed,))

    def actions(state: GameState) -> list[Action]:
        _, k, x0, edge, x2 = _forbidden_site(replace(state, fleets={}))
        free = next(
            n
            for n in _sea_next_to(replace(state, fleets={}), 1, 99)
            if n not in (k, edge) and n not in polyphemus_shore(state)
        )
        return [
            RecruitFleets(1, (edge,)),  # le rivage de Polyphème
            RecruitFleets(1, (k,)),  # le Kraken
            RecruitFleets(1, (free,)),  # accepté
            MoveFleets(1, x0, 1, (FleetStep(edge),)),  # s'arrêter sur le rivage
            MoveFleets(1, x0, 2, (FleetStep(edge, drop=1), FleetStep(x2))),  # y laisser une flotte
            MoveFleets(1, x0, 1, (FleetStep(k),)),  # entrer chez le Kraken
            MoveFleets(1, x0, 2, (FleetStep(edge), FleetStep(x2))),  # traverser le rivage : accepté
        ]

    return _acting([(1, God.POSEIDON), (2, God.ARES)], fix=fix), actions


def _script_kraken_wall() -> Script:
    """Flottes autour du Kraken : les plus courts chemins contournent sa case (liste des coups
    légaux seulement : le C++ doit produire les mêmes chemins que `reachable_in`)."""

    def fix(state: GameState) -> GameState:
        k = _cells(state.board.sea)[20]
        ring = {n for n in k.neighbors() if n in state.board.sea}
        outer = {n for r in ring for n in r.neighbors() if n in state.board.sea} - ring - {k}
        mine = {c: (1, 2) for c in _cells(ring | outer)}
        others = {p: o for p, o in state.fleets.items() if o[0] != 1 and p not in mine and p != k}
        return replace(state, fleets={**others, **mine}, kraken=k)

    def actions(state: GameState) -> list[Action]:
        return [EndTurn(1)]

    return _acting([(1, God.POSEIDON), (2, God.ARES)], fix=fix), actions


def _script_removal() -> Script:
    port, fort, temple = Building.PORT, Building.FORTRESS, Building.TEMPLE

    def fix(state: GameState) -> GameState:
        # joueur 1 : îles 6 (3 emplacements) et 7 (2) ; Port en double, Athéna ajoute l'Université
        layout: dict[tuple[int, int], Building | None] = {
            (6, 0): port,
            (6, 1): fort,
            (7, 0): temple,
            (7, 1): port,
            (11, 0): Building.UNIVERSITY,  # chez le joueur 2 : on ne peut pas la retirer
        }
        return _with_buildings(state, layout)

    def actions(state: GameState) -> list[Action]:
        a, b = 6, 7
        return [
            Build(1, a, 2, b),  # deux Ports : indiquer lesquels retirer
            Build(1, a, 2, b, ((a, 0), (a, 1), (b, 0), (b, 0))),  # deux fois la même case
            Build(1, a, 2, b, ((a, 0), (a, 1), (b, 0), (b, 2))),  # emplacement inexistant
            Build(1, a, 2, b, ((a, 0), (a, 1), (b, 0))),  # 3 emplacements seulement
            Build(1, a, 2, b, ((a, 0), (a, 1), (b, 0), (11, 0))),  # bâtiment d'un autre joueur
            Build(1, a, 2, b, ((a, 0), (a, 1), (b, 0), (a, 3))),  # emplacement inexistant
            Build(1, a, 2, b, ((a, 0), (a, 1), (b, 0), (a, 2))),  # accepté
            Build(1, a, 0, None, ((a, 0),)),  # pas de Métropole à créer : rien à retirer
            Build(1, b, 1, a),  # emplacement 1 de l'île 7, bloqué par la Métropole
            Build(1, a, 0, b),  # accepté : 4 types non réunis, l'île de la Métropole est ignorée
        ]

    return _acting([(1, God.ATHENA), (2, God.ZEUS)], fix=fix), actions


def _walk(state: GameState, start: Hex, length: int, taken: set[Hex]) -> list[Hex] | None:
    """Une chaîne de `length` cases de mer libres et voisines deux à deux, à partir de `start`."""
    if length == 0:
        return []
    if start not in state.board.sea or start in taken or start in state.fleets:
        return None
    for n in sorted(start.neighbors(), key=lambda h: (h.x, h.y)):
        rest = _walk(state, n, length - 1, taken | {start})
        if rest is not None:
            return [start, *rest]
    return None


def _free_chain(state: GameState, player: int, length: int) -> list[Hex]:
    near = sorted(
        (
            h
            for h in state.board.sea
            if any(
                state.island_owner.get(state.board.land.get(n, 0)) == player for n in h.neighbors()
            )
        ),
        key=lambda h: (h.x, h.y),
    )
    for start in near:
        chain = _walk(state, start, length, set())
        if chain is not None:
            return chain
    raise AssertionError("pas de chaîne libre")


def _script_fleet_moves(gold: int = 100) -> Script:
    def fix(state: GameState) -> GameState:
        c = _free_chain(state, 1, 6)
        fleets = {p: o for p, o in state.fleets.items() if o[0] != 1}
        fleets.update({c[0]: (1, 3), c[2]: (1, 2), c[4]: (2, 1)})
        return replace(state, fleets=fleets)

    def actions(state: GameState) -> list[Action]:
        c = sorted((p for p, o in state.fleets.items() if o[0] == 1), key=lambda h: (h.x, h.y))
        # la chaîne est reconstruite depuis les piles posées : c0 (3 flottes), c2 (2), ennemi en c4
        chain = _free_chain(replace(state, fleets={}), 1, 6)
        c0, c1, c2, c3, c4, c5 = chain
        del c
        land = next(
            (n for n in c0.neighbors() if n in state.board.land),
            c0,
        )
        move = MoveFleets
        return [
            move(1, c0, 1, (FleetStep(c1),)),  # accepté
            move(1, c0, 2, (FleetStep(c1, pickup=1), FleetStep(c2, drop=1))),  # ramasse, laisse
            move(1, c2, 1, (FleetStep(c5),)),  # case non voisine
            move(1, c2, 0, (FleetStep(c3),)),  # aucune flotte
            move(1, c2, 9, (FleetStep(c3),)),  # trop de flottes
            move(1, c5, 1, (FleetStep(c4),)),  # rien à l'origine
            move(1, c2, 1, ()),  # aucune case
            move(1, c2, 1, (FleetStep(c3, pickup=1),)),  # rien à ramasser en c3
            move(1, c2, 1, (FleetStep(c3, drop=5),)),  # laisse plus que le groupe
            move(1, c2, 1, (FleetStep(c3, drop=1), FleetStep(c2))),  # plus de flotte à déplacer
            move(
                1, c2, 1, (FleetStep(c3), FleetStep(c4), FleetStep(c5))
            ),  # s'arrête devant l'ennemi
            move(1, c2, 1, (FleetStep(c3), FleetStep(land))),  # pas une case de mer
            move(1, c2, 2, (FleetStep(c3), FleetStep(c2), FleetStep(c1))),  # accepté, 3 pas
            move(2, c4, 1, (FleetStep(c5),)),  # ce n'est pas au joueur 2
        ]

    return _acting([(1, God.POSEIDON), (2, God.ARES)], gold=gold, fix=fix), actions


def _script_fleet_gold() -> Script:
    setup, actions = _script_fleet_moves(gold=2)

    def few(state: GameState) -> list[Action]:
        return actions(state)[:2] + actions(state)[12:13] * 2

    return setup, few


def _chain_to(state: GameState, player: int, start: int, goal: int) -> list[Hex]:
    """Cases de mer libres reliant deux îles (plus court chemin), pour une chaîne de flottes."""
    board = state.board
    tiles_start = board.islands[start].tiles
    tiles_goal = set(board.islands[goal].tiles)
    queue = [
        (h, [h])
        for h in sorted(board.sea, key=lambda h: (h.x, h.y))
        if any(n in tiles_start for n in h.neighbors()) and h not in state.fleets
    ]
    seen = {h for h, _ in queue}
    while queue:
        here, path = queue.pop(0)
        if any(n in tiles_goal for n in here.neighbors()):
            return path
        for n in sorted(here.neighbors(), key=lambda h: (h.x, h.y)):
            if n in board.sea and n not in seen and n not in state.fleets:
                seen.add(n)
                queue.append((n, [*path, n]))
    raise AssertionError("pas de chaîne")


def _script_troop_moves(metropolis: bool = False) -> Script:
    """Joueur 1 (îles 6, 7) : prises sans combat, règle de la dernière île."""

    def fix(state: GameState) -> GameState:
        troops = {i: o for i, o in state.troops.items() if o[0] == 1}
        troops[6], troops[7] = (1, 4), (1, 1)
        fleets = {p: o for p, o in state.fleets.items() if o[0] != 1}
        state = replace(state, troops=troops)
        for goal in (5, 11, 3):  # île neutre, île d'un joueur qui en a deux, sa dernière île
            for h in _chain_to(replace(state, fleets=fleets), 1, 6, goal):
                fleets[h] = (1, 1)
        state = replace(state, fleets=fleets)
        if metropolis:
            buildings = dict(state.buildings)
            buildings[3] = with_metropolis(
                buildings[3]
            )  # île 3 : Métropole => la conquête fait gagner
            buildings[7] = with_metropolis(buildings[7])
            state = replace(state, buildings=buildings)
        return state

    def actions(state: GameState) -> list[Action]:
        move = MoveTroops
        return [
            move(1, 6, 6, 1),  # même île
            move(1, 6, 5, 0),  # aucune troupe
            move(1, 6, 5, 9),  # trop de troupes
            move(1, 8, 5, 1),  # pas de troupes sur l'île 8
            move(1, 6, 0, 1),  # île inconnue
            move(1, 6, 99, 1),  # île inconnue
            move(1, 6, 5, 1),  # accepté : île neutre prise, il reste 3 troupes
            move(1, 6, 5, 3),  # accepté : l'île 6 reste au joueur, sans troupe
            move(1, 5, 6, 2),  # retour : on rejoint sa propre île
            move(1, 7, 11, 1),  # pas de chaîne depuis l'île 7 (flottes non voisines)
            move(1, 6, 11, 1),  # île d'un joueur qui en a plusieurs : prise sans combat
            move(1, 6, 3, 1),  # dernière île du joueur 2 : refusé sauf Métropole
            move(2, 3, 6, 1),  # ce n'est pas au joueur 2
        ]

    return _acting([(1, God.ARES), (2, God.POSEIDON)], fix=fix), actions


def _script_last_island_two_players(metropolises: int) -> Script:
    """À deux joueurs, la conquête de la dernière île adverse demande 3 Métropoles en tout."""

    def fix(state: GameState) -> GameState:
        state = _owning(state, 2, [1])
        troops = {3: (1, 3)}
        fleets = {p: o for p, o in state.fleets.items() if o[0] != 1}
        for h in _chain_to(replace(state, fleets=fleets), 1, 3, 1):
            fleets[h] = (1, 1)
        layout: dict[tuple[int, int], Building | None] = {(1, 0): None, (3, 0): None}
        if metropolises == 2:
            layout[(4, 0)] = None
        return _with_buildings(replace(state, troops=troops, fleets=fleets), layout)

    def actions(state: GameState) -> list[Action]:
        return [MoveTroops(1, 3, 1, 1)]

    return _acting([(1, God.ARES), (2, God.POSEIDON)], fix=fix), actions


SCRIPTS: list[
    tuple[int, int, Callable[[GameState], GameState], Callable[[GameState], list[Action]]]
] = [
    (5, 61, *_script_fleet_limit()),
    (5, 62, *_script_troop_limit()),
    (5, 63, *_script_priest_pool()),
    (5, 64, *_script_foreign_troops()),
    (5, 65, *_script_metropolis_taken()),
    (5, 66, *_script_metropolis_overwrite()),
    (5, 67, *_script_removal()),
    (5, 68, *_script_fleet_moves()),
    (5, 69, *_script_fleet_gold()),
    (5, 70, *_script_troop_moves()),
    (5, 71, *_script_troop_moves(metropolis=True)),
    (5, 74, *_script_creature_buy(0)),
    (5, 75, *_script_creature_buy(2)),
    (5, 76, *_script_creature_buy(5)),
    (5, 77, *_script_creature_apollo_and_poor()),
    (5, 78, *_script_creature_gold(4)),
    (5, 79, *_script_creature_gold(1)),
    (5, 80, *_script_replace(100, 3)),
    (5, 81, *_script_replace(100, 1)),
    (5, 82, *_script_replace(100, 0)),
    (5, 83, *_script_replace(3, 1)),
    (5, 84, *_script_replace(0, 0)),
    (5, 85, *_script_siren(False)),
    (5, 86, *_script_siren(True)),
    (5, 87, *_script_pegasus()),
    (5, 88, *_script_giant()),
    (5, 89, *_script_cyclops(True)),
    (5, 90, *_script_cyclops(False)),
    (5, 91, *_script_sphinx()),
    (5, 97, *_script_cyclops_metropolis()),
    (5, 92, *_script_harpy()),
    (5, 93, *_script_griffin()),
    (5, 94, *_script_satyr()),
    (5, 95, *_script_satyr(owned_all=True)),
    (5, 96, *_script_dryad()),
    (5, 98, *_script_sylph()),
    (5, 99, *_script_chimera(Creature.FATES)),
    (5, 100, *_script_chimera(Creature.GIANT)),
    (5, 101, *_script_chimera(Creature.SIREN)),
    (5, 102, *_script_chimera(Creature.SYLPH)),
    (5, 103, *_script_chimera(Creature.PEGASUS)),
    (5, 104, *_script_figurines()),
    (5, 105, *_script_figurine_release()),
    (5, 106, *_script_chiron()),
    (5, 107, *_script_chiron_others(Creature.HARPY)),
    (5, 108, *_script_chiron_others(Creature.PEGASUS)),
    (5, 109, *_script_medusa_troops()),
    (5, 110, *_script_polyphemus(boxed=False, kraken=False)),
    (5, 111, *_script_polyphemus(boxed=True, kraken=False)),
    (5, 112, *_script_polyphemus(boxed=False, kraken=True)),
    (5, 113, *_script_kraken(20)),
    (5, 114, *_script_kraken(6)),
    (5, 115, *_script_forbidden_seas()),
    (5, 116, *_script_kraken_wall()),
    (2, 72, *_script_last_island_two_players(1)),
    (2, 73, *_script_last_island_two_players(2)),
]


# --- combats pilotés -----------------------------------------------------------------------------
# Un coup d'ouverture scripté, puis une politique de décision joue le combat jusqu'au bout. Les
# graines varient les dés : chaque issue (élimination, égalité, retraite) se rencontre.


def _bonus_site(state: GameState, attacker: int, defender: int) -> tuple[Hex, Hex, int]:
    """(case du défenseur, case voisine libre de l'attaquant, île du défenseur voisine)."""
    for cell in sorted(state.board.sea, key=lambda h: (h.x, h.y)):
        if cell in state.fleets:
            continue
        islands = {state.board.land[n] for n in cell.neighbors() if n in state.board.land}
        mine = [i for i in sorted(islands) if state.island_owner.get(i) == defender]
        free = [
            n
            for n in sorted(cell.neighbors(), key=lambda h: (h.x, h.y))
            if n in state.board.sea and n not in state.fleets
        ]
        if mine and free:
            return cell, free[0], mine[0]
    raise AssertionError("pas de site")


def _script_sea_battle(
    attackers: int,
    defenders: int,
    bonus: bool = False,
    recruit: bool = False,
    forbid: str | None = None,
) -> Script:
    def fix(state: GameState) -> GameState:
        fleets = {p: o for p, o in state.fleets.items() if o[0] not in (1, 2)}
        if bonus or recruit:
            there, here, island = _bonus_site(state, 2, 2)
            if recruit:  # le joueur 1 recrute sur la mer d'un voisin de sa propre île
                there = _free_chain(state, 1, 1)[0]
            fleets[there] = (2, defenders)
            if not recruit:
                fleets[here] = (1, attackers)
            buildings = dict(state.buildings)
            if bonus and not recruit:
                buildings[island] = with_metropolis(buildings[island])
                state = replace(state, buildings=buildings)
        else:
            c = _free_chain(state, 1, 3)
            fleets[c[0]], fleets[c[1]] = (1, attackers), (2, defenders)
        state = replace(state, fleets=fleets)
        if forbid is not None:  # le défenseur ne peut pas se replier sur toutes les cases voisines
            target = next(p for p, o in fleets.items() if o[0] == 2)
            around = _cells(
                n for n in target.neighbors() if n in state.board.sea and n not in fleets
            )
            if forbid == "kraken":
                state = replace(state, kraken=around[0])
            else:  # le rivage d'une île habitée par Polyphème
                island = next(
                    state.board.land[n] for n in target.neighbors() if n in state.board.land
                )
                state = replace(state, figurines=(Figurine(Creature.POLYPHEMUS, 3, island),))
        return state

    def opening(state: GameState) -> list[Action]:
        mine = [p for p, o in state.fleets.items() if o[0] == 1]
        theirs = [p for p, o in state.fleets.items() if o[0] == 2]
        if recruit:
            return [RecruitFleets(1, (theirs[0],) * min(attackers, 3))]
        origin, target = mine[0], theirs[0]
        return [MoveFleets(1, origin, attackers, (FleetStep(target),))]

    return _acting([(1, God.POSEIDON), (2, God.ARES)], fix=fix), opening


def _script_land_battle(
    attackers: int,
    defenders: int,
    fortress: bool,
    defender_chain: bool,
    figurines: tuple[Figurine, ...] = (),
) -> Script:
    def fix(state: GameState) -> GameState:
        troops = {i: o for i, o in state.troops.items() if o[0] not in (1, 2)}
        troops[6] = (1, attackers)
        if defenders:  # sans troupe, seul un Minotaure peut défendre l'île
            troops[11] = (2, defenders)
        fleets = {p: o for p, o in state.fleets.items() if o[0] not in (1, 2)}
        for h in _chain_to(replace(state, fleets=fleets), 1, 6, 11):
            fleets[h] = (1, 1)
        if defender_chain:  # le défenseur peut se replier sur l'île 3 (ou sur une autre)
            for h in _chain_to(replace(state, fleets=fleets), 2, 11, 3):
                fleets[h] = (2, 1)
        state = replace(state, troops=troops, fleets=fleets, figurines=figurines)
        if fortress:
            state = _with_buildings(state, {(11, 2): Building.FORTRESS, (11, 3): Building.FORTRESS})
        return state

    def opening(state: GameState) -> list[Action]:
        return [MoveTroops(1, 6, 11, state.troops[6][1])]

    return _acting([(1, God.ARES), (2, God.POSEIDON)], fix=fix), opening


def _battle_policy(kind: str, rng: random.Random) -> Callable[[GameState, int], Action]:
    def decide(state: GameState, step: int) -> Action:
        battle = state.battle
        assert battle is not None and battle.deciding is not None
        decider = battle.deciding
        options = valid_retreats(state, battle, decider)
        if step == 0:  # d'abord des coups refusés : ce n'est pas le bon joueur, ni le bon lieu
            other = 1 if decider != 1 else 2
            wrong: list[Action] = [
                Stand(other),
                _random_end_turn(state, rng, False),
                Retreat(decider, 99),
            ]
            return rng.choice(wrong)
        if kind == "retreat" and options:
            return Retreat(decider, rng.choice(options))
        if kind == "mixed" and options and rng.random() < 0.5:
            return Retreat(decider, rng.choice(options))
        if kind == "bad" and step == 1:  # une destination qui n'est pas permise
            return Retreat(decider, 98)
        return Stand(decider)

    return decide


def play_battle(players: int, seed: int, script: Script, policy: str) -> dict[str, Any]:
    setup, opening = script
    rng = RecordingRandom(seed)
    state, _ = new_game(load_map(players), rng)
    state = setup(state)
    rng.draws = []
    decide = _battle_policy(policy, random.Random(seed))
    trace: dict[str, Any] = {"players": players, "seed": seed, "from_snapshot": True}
    trace["initial"] = {"state": snapshot(state), "events": [], "legal": _legal(state)}
    trace["steps"] = []
    queue = list(opening(state))
    step = 0  # décisions demandées jusqu'ici
    while queue or (state.battle is not None and step < 80):
        if queue:
            action = queue.pop(0)
        else:
            action = decide(state, step)
            step += 1
        try:
            state, events = _apply(state, action, rng)
        except IllegalAction:
            trace["steps"].append({"action": to_data(action), "ok": False})
            continue
        trace["steps"].append(
            {
                "action": to_data(action),
                "ok": True,
                "events": [event_data(e) for e in events],
                "state": snapshot(state),
                "legal": _legal(state),
            }
        )
    trace["draws"] = rng.draws
    trace["final_phase"] = state.phase.value
    return trace


def play_script(
    players: int,
    seed: int,
    setup: Callable[[GameState], GameState],
    actions: Callable[[GameState], list[Action]],
) -> dict[str, Any]:
    rng = RecordingRandom(seed)
    state, _ = new_game(load_map(players), rng)
    state = setup(state)
    rng.draws = []
    trace: dict[str, Any] = {"players": players, "seed": seed, "from_snapshot": True}
    trace["initial"] = {"state": snapshot(state), "events": [], "legal": _legal(state)}
    trace["steps"] = []
    for action in actions(state):
        try:
            state, events = _apply(state, action, rng)
        except IllegalAction:
            trace["steps"].append({"action": to_data(action), "ok": False})
            continue
        trace["steps"].append(
            {
                "action": to_data(action),
                "ok": True,
                "events": [event_data(e) for e in events],
                "state": snapshot(state),
                "legal": _legal(state),
            }
        )
    trace["draws"] = rng.draws
    trace["final_phase"] = state.phase.value
    return trace


GAME_SCENARIOS: list[tuple[int, int, int, Callable[[GameState], GameState] | None]] = [
    *((players, seed, 4, None) for players in (2, 3, 4, 5) for seed in (11, 12)),
    (5, 21, 3, _with_metropolises({3: 2})),  # victoire à la fin du premier cycle
    (5, 22, 3, _with_metropolises({2: 2, 4: 2}, {4: 50})),  # le plus riche l'emporte
    (
        4,
        30,
        3,
        _with_metropolises({1: 2, 2: 2}, {1: 9, 2: 9}),
    ),  # égalité : deux vainqueurs (graine choisie)
    (2, 24, 3, _with_metropolises({1: 3}, owned_only=False)),  # 3 Métropoles à 2 joueurs
    (2, 25, 3, _with_metropolises({1: 2})),  # 2 Métropoles ne suffisent pas à 2 joueurs
    (5, 26, 3, _single_island(1)),  # une seule île : Apollon rapporte 4 PO
    # des figurines et le Kraken déjà en jeu : elles partent au début du tour de leur propriétaire
    *((5, seed, 3, _preplaced()) for seed in (27, 28, 29)),
    # positions préparées pour les Métropoles (graines choisies : plusieurs Métropoles, retraits
    # précisés, refus variés) : (joueurs, graine, doublons de Port, Philosophes)
    *(
        (players, seed, 3, _stocked(seed % 4, duplicates, philosophers, 12 if philosophers else 40))
        for players, seed, duplicates, philosophers in [
            (5, 103, True, 3),
            (5, 103, False, 3),
            (5, 123, True, 3),
            (5, 112, False, 0),
            (4, 110, False, 3),
            (5, 125, False, 0),
            (4, 128, True, 0),
            (3, 113, True, 0),
            (2, 127, True, 3),
            (5, 127, False, 3),
        ]
    ),
]


BATTLES: list[tuple[int, int, Script, str]] = [
    # combats navals : (joueurs, graine, scénario, politique de décision)
    *(
        (5, 100 + seed, _script_sea_battle(3, 2), policy)
        for seed, policy in enumerate(
            ["stand", "stand", "stand", "retreat", "mixed", "bad", "mixed"]
        )
    ),
    *(
        (5, 120 + seed, _script_sea_battle(2, 3, bonus=True), policy)
        for seed, policy in enumerate(["stand", "stand", "mixed", "retreat", "stand"])
    ),
    *(
        (5, 140 + seed, _script_sea_battle(3, 2, recruit=True), policy)
        for seed, policy in enumerate(["stand", "stand", "mixed", "retreat"])
    ),
    # combats terrestres : avec ou sans Forteresse, avec ou sans repli possible du défenseur
    *(
        (5, 160 + seed, _script_land_battle(4, 2, fortress=False, defender_chain=False), policy)
        for seed, policy in enumerate(["stand", "stand", "stand", "retreat", "mixed"])
    ),
    *(
        (5, 180 + seed, _script_land_battle(3, 3, fortress=True, defender_chain=True), policy)
        for seed, policy in enumerate(["stand", "stand", "mixed", "retreat", "mixed", "bad"])
    ),
    *(
        (5, 200 + seed, _script_land_battle(2, 2, fortress=False, defender_chain=True), policy)
        for seed, policy in enumerate(["stand", "retreat", "mixed", "mixed"])
    ),
    # le Minotaure (2 troupes) défend seul ou avec des troupes ; il ne bat jamais en retraite
    *(
        (5, 220 + seed, _script_land_battle(4, defenders, False, True, (minotaur,)), policy)
        for seed, (defenders, minotaur, policy) in enumerate(
            [
                (0, Figurine(Creature.MINOTAUR, 2, 11), "stand"),
                (0, Figurine(Creature.MINOTAUR, 2, 11), "stand"),
                (0, Figurine(Creature.MINOTAUR, 2, 11), "mixed"),
                (2, Figurine(Creature.MINOTAUR, 2, 11), "stand"),
                (2, Figurine(Creature.MINOTAUR, 2, 11), "retreat"),
                (1, Figurine(Creature.MINOTAUR, 2, 11), "stand"),
                (2, Figurine(Creature.MINOTAUR, 3, 11), "retreat"),  # celui d'un autre joueur
                (0, Figurine(Creature.MINOTAUR, 3, 11), "stand"),  # sans effet : l'île est prise
            ]
        )
    ),
    # la Méduse immobilise les troupes du défenseur : pas de retraite possible
    *(
        (
            5,
            240 + seed,
            _script_land_battle(3, 3, False, True, (Figurine(Creature.MEDUSA, 4, 11),)),
            policy,
        )
        for seed, policy in enumerate(["retreat", "mixed", "stand"])
    ),
    # sur mer, pas de retraite vers le Kraken ni vers le rivage d'un Polyphème
    *(
        (5, 250 + seed, _script_sea_battle(3, 3, forbid=forbid), policy)
        for seed, (forbid, policy) in enumerate(
            [("kraken", "retreat"), ("kraken", "mixed"), ("shore", "retreat"), ("shore", "mixed")]
        )
    ),
]


def build_games() -> str:
    traces = [play(*scenario) for scenario in GAME_SCENARIOS]
    traces += [play_script(*script) for script in SCRIPTS]
    traces += [play_battle(*battle) for battle in BATTLES]
    return json.dumps(traces, sort_keys=True, separators=(",", ":")) + "\n"


def build_cycle() -> str:
    cases = [*_arrange_cases(), *_refresh_cases()]
    return json.dumps(cases, sort_keys=True, separators=(",", ":")) + "\n"


if __name__ == "__main__":
    TRACES.write_text(build(), encoding="utf-8", newline="\n")
    CYCLE_TRACES.write_text(build_cycle(), encoding="utf-8", newline="\n")
    GAME_TRACES.write_text(build_games(), encoding="utf-8", newline="\n")
