"""Énumération des coups légaux (`iraklia.legal`) : base des bots à recherche."""

import random
from dataclasses import replace

import pytest

from iraklia.board import load_map
from iraklia.cards import Building, Creature, God
from iraklia.combat import valid_retreats
from iraklia.creatures import (
    BuyCreature,
    ChimeraEffect,
    CyclopsEffect,
    ReplaceCreature,
)
from iraklia.engine import (
    Action,
    Build,
    EndTurn,
    PlaceBid,
    RecruitPhilosophers,
    Retreat,
    Stand,
    apply,
    new_game,
)
from iraklia.figurines import PolyphemusEffect
from iraklia.legal import current_player, legal_actions
from iraklia.movement import MoveFleets
from iraklia.state import Battle, Figurine, GameState, Phase, TurnState

from .boards import make_board
from .test_movement import ME, h, setup
from .test_playout import candidates

FOE = 2


def start(seed: int = 3) -> tuple[GameState, random.Random]:
    rng = random.Random(seed)
    state, _ = new_game(load_map(5), rng)
    return state, rng


def advance(state: GameState, rng: random.Random) -> GameState:
    """Joue un coup légal au hasard, en finissant son tour assez souvent pour avancer."""
    actions = legal_actions(state)
    ends = [a for a in actions if isinstance(a, EndTurn)]
    if state.phase is Phase.ACTIONS and state.battle is None and rng.random() < 0.4:
        return apply(state, rng.choice(ends), rng)[0]
    return apply(state, rng.choice(actions), rng)[0]


# --- qui décide ---------------------------------------------------------------------------------


def test_current_player_follows_the_phases() -> None:
    state, rng = start()
    assert current_player(state) == state.turn_order[0]
    first = state.turn_order[0]
    state = apply(state, PlaceBid(first, state.gods_visible[0], 1), rng)[0]
    assert current_player(state) == state.turn_order[1]
    # le joueur délogé rejoue aussitôt
    second = state.turn_order[1]
    state = apply(state, PlaceBid(second, state.gods_visible[0], 2), rng)[0]
    assert state.displaced is not None and current_player(state) == first


def test_current_player_in_actions_battle_and_end() -> None:
    state = setup(God.POSEIDON)
    assert current_player(state) == ME
    fought = replace(state, battle=Battle("sea", h(3), ME, 1, FOE, deciding=FOE))
    assert current_player(fought) == FOE
    done = replace(state, phase=Phase.FINISHED)
    assert current_player(done) is None
    assert legal_actions(done) == []


# --- parties aléatoires -------------------------------------------------------------------------


@pytest.mark.parametrize("seed", range(6))
def test_playouts_always_have_legal_actions_for_the_deciding_player(seed: int) -> None:
    state, rng = start(seed)
    for _ in range(250):
        if state.phase is Phase.FINISHED:
            break
        actions = legal_actions(state)
        assert actions
        assert len(set(actions)) == len(actions)
        assert {a.player for a in actions} == {current_player(state)}
        state = advance(state, rng)


@pytest.mark.parametrize("seed", range(6))
def test_simple_moves_of_the_random_player_are_all_enumerated(seed: int) -> None:
    state, rng = start(seed)
    for _ in range(150):
        if state.phase is Phase.FINISHED:
            break
        legal = set(legal_actions(state))
        for action in list(candidates(state, rng)):
            try:
                apply(state, action, random.Random(0))
            except Exception:  # noqa: BLE001  (illégale : rien à vérifier)
                continue
            assert action in legal, action
        state = advance(state, rng)


def test_bids_start_above_the_current_offer() -> None:
    state, rng = start()
    god = state.gods_visible[0]
    state = apply(state, PlaceBid(state.turn_order[0], god, 3), rng)[0]
    raises = [a.amount for a in legal_actions(state) if isinstance(a, PlaceBid) and a.god is god]
    assert raises and min(raises) == 4


def test_apollo_asks_for_an_island_only_for_the_first_pawn() -> None:
    state = replace(setup(God.APOLLO), apollo_order=(ME, 3))
    ends = [a for a in legal_actions(state) if isinstance(a, EndTurn)]
    assert ends == [EndTurn(ME, 1)]  # ME possède l'île 1 : sans île, le marqueur est refusé
    later = replace(state, action_order=((3, God.APOLLO), (ME, God.APOLLO)), action_cursor=1)
    assert [a for a in legal_actions(later) if isinstance(a, EndTurn)] == [EndTurn(ME)]


# --- combats ------------------------------------------------------------------------------------


def test_battle_offers_stand_and_every_retreat() -> None:
    state = setup(God.POSEIDON, fleets={h(3): (FOE, 1), h(1): (ME, 1)})
    battle = Battle("sea", h(3), attacker=ME, attackers=1, defender=FOE, deciding=ME)
    state = replace(state, battle=battle)
    actions = legal_actions(state)
    assert Stand(ME) in actions
    expected = valid_retreats(state, battle, ME)
    assert expected  # le test n'a de sens que s'il y a des retraites
    assert {a.to for a in actions if isinstance(a, Retreat)} == set(expected)


# --- créatures ----------------------------------------------------------------------------------


def rich_state(creature: Creature) -> GameState:
    """Un plateau où chaque créature a au moins un effet jouable."""
    state = setup(
        God.ARES,
        fleets={
            h(1): (ME, 2),
            h(3): (FOE, 1),
            h(4): (FOE, 1),
            h(5): (FOE, 1),
            h(6): (FOE, 1),
        },
        troops={1: (ME, 2), 2: (FOE, 1)},
        owners={1: ME, 2: FOE, 3: ME},
        gold=20,
    )
    players = list(state.players)
    players[ME - 1] = replace(players[ME - 1], priests=1, philosophers=1)
    players[FOE - 1] = replace(players[FOE - 1], priests=1, philosophers=1)
    return replace(
        state,
        players=tuple(players),
        buildings={1: (Building.PORT,), 2: (Building.TEMPLE,), 3: (Building.FORTRESS,)},
        creature_track=(creature, None, None),
        creature_discard=(Creature.FATES, Creature.MEDUSA, Creature.CHIMERA),
    )


@pytest.mark.parametrize("creature", list(Creature))
def test_every_creature_has_a_legal_purchase(creature: Creature) -> None:
    state = rich_state(creature)
    buys = [a for a in legal_actions(state) if isinstance(a, BuyCreature)]
    assert buys, creature
    for buy in buys:
        apply(state, buy, random.Random(0))  # chacun est bien acceptable


def test_creatures_that_are_too_expensive_or_missing_are_skipped() -> None:
    state = rich_state(Creature.FATES)
    broke = replace(state, players=(replace(state.player(ME), gold=1), *state.players[1:]))
    assert not [a for a in legal_actions(broke) if isinstance(a, BuyCreature)]
    nothing = replace(state, creature_track=(None, None, None))
    assert not [a for a in legal_actions(nothing) if isinstance(a, BuyCreature)]


def test_chimera_copies_what_is_in_the_discard() -> None:
    chimeras = [
        a.effect
        for a in legal_actions(rich_state(Creature.CHIMERA))
        if isinstance(a, BuyCreature) and isinstance(a.effect, ChimeraEffect)
    ]
    assert {c.pick for c in chimeras} == {Creature.FATES, Creature.MEDUSA}


def test_zeus_can_also_replace_the_track() -> None:
    state = replace(rich_state(Creature.FATES), action_order=((ME, God.ZEUS), (3, God.APOLLO)))
    assert ReplaceCreature(ME, 0) in legal_actions(state)


def test_polyphemus_pushes_neighbours_or_cancels_with_another_figurine() -> None:
    state = rich_state(Creature.POLYPHEMUS)
    polyphemus = [
        a.effect
        for a in legal_actions(state)
        if isinstance(a, BuyCreature) and isinstance(a.effect, PolyphemusEffect)
    ]
    assert any(e.pushes for e in polyphemus)
    cancelled = replace(state, figurines=(Figurine(Creature.MEDUSA, FOE, 3),))
    assert PolyphemusEffect(3) in [
        a.effect for a in legal_actions(cancelled) if isinstance(a, BuyCreature)
    ]


def test_polyphemus_destroys_a_fleet_that_cannot_flee() -> None:
    state = setup(God.ARES, fleets={h(3): (FOE, 1)}, sea=[(3, 0)])
    state = replace(state, creature_track=(Creature.POLYPHEMUS, None, None))
    effects = [a.effect for a in legal_actions(state) if isinstance(a, BuyCreature)]
    assert PolyphemusEffect(3, ((h(3), None),)) in effects


# --- bâtiments et Métropole ---------------------------------------------------------------------


def building_state(god: God, buildings: dict[int, tuple[Building | None, ...]]) -> GameState:
    islands = {1: [(0, 0), (0, 1)], 2: [(7, 0), (7, 1)], 3: [(3, 1)]}
    board = make_board([(x, 0) for x in range(1, 7)], islands, players=3)
    state, _ = new_game(board, random.Random(0))
    players = list(state.players)
    players[ME - 1] = replace(players[ME - 1], gold=10)
    return replace(
        state,
        players=tuple(players),
        island_owner={1: ME, 2: ME, 3: ME},
        buildings=buildings,
        phase=Phase.ACTIONS,
        action_order=((ME, god), (3, God.APOLLO)),
        action_cursor=0,
        turn=TurnState(),
    )


def test_fourth_building_creates_a_metropolis_on_any_island() -> None:
    state = building_state(
        God.ATHENA,
        {1: (Building.PORT, None), 2: (Building.FORTRESS, Building.TEMPLE), 3: (None,)},
    )
    builds = [a for a in legal_actions(state) if isinstance(a, Build)]
    assert Build(ME, 1, 1, 1) in builds  # université sur l'île 1, Métropole sur l'île 1
    assert Build(ME, 3, 0, 2) in builds
    assert not any(b.metropolis_island is None for b in builds if b.slot == 1 and b.island == 1)


def test_duplicated_building_types_ask_which_one_to_remove() -> None:
    state = building_state(
        God.ATHENA,
        {1: (Building.PORT, Building.PORT), 2: (Building.FORTRESS, Building.TEMPLE), 3: (None,)},
    )
    builds = [a for a in legal_actions(state) if isinstance(a, Build) and a.remove]
    assert {b.remove[0] for b in builds} == {(1, 0), (1, 1)}


def test_philosophers_name_the_metropolis_island() -> None:
    state = building_state(God.ATHENA, {1: (None, None), 2: (None, None), 3: (None,)})
    players = list(state.players)
    players[ME - 1] = replace(players[ME - 1], philosophers=3)
    actions = legal_actions(replace(state, players=tuple(players)))
    assert RecruitPhilosophers(ME, 1, (1,)) in actions
    assert RecruitPhilosophers(ME) not in actions


def test_cyclops_can_complete_a_metropolis() -> None:
    state = building_state(
        God.ARES,
        {1: (Building.PORT, Building.PORT), 2: (Building.FORTRESS, Building.TEMPLE), 3: (None,)},
    )
    state = replace(state, creature_track=(Creature.CYCLOPS, None, None))
    effects = [a.effect for a in legal_actions(state) if isinstance(a, BuyCreature)]
    assert any(isinstance(e, CyclopsEffect) and e.metropolis_island for e in effects)


def test_fleet_moves_skip_the_kraken_square() -> None:
    state = setup(God.POSEIDON, fleets={h(1): (ME, 1)})
    state = replace(state, kraken=h(2))
    moves = [a for a in legal_actions(state) if isinstance(a, MoveFleets)]
    assert moves and all(h(2) not in [s.to for s in m.steps] for m in moves)


def test_actions_are_hashable_and_stable() -> None:
    state, _ = start()
    first: list[Action] = legal_actions(state)
    assert first == legal_actions(state)
    assert len({hash(a) for a in first}) > 1
