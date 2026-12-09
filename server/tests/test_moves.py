import random
from dataclasses import replace

import pytest

from iraklia.board import load_map
from iraklia.cards import Building, God
from iraklia.engine import EndTurn, IllegalAction, apply, new_game
from iraklia.hexgrid import Hex
from iraklia.moves import (
    Build,
    RecruitFleets,
    RecruitPhilosophers,
    RecruitPriests,
    RecruitTroops,
    fleets_in_play,
    place_metropolis,
    troops_in_play,
)
from iraklia.state import GameState, Phase, TurnState

from .boards import make_board

RNG = random.Random(0)
ME = 1


def acting(god: God, gold: int = 30, player: int = ME) -> GameState:
    """Partie de la carte à 5 joueurs, au tour d'actions de `player` avec `god`."""
    state, _ = new_game(load_map(5), random.Random(5))
    players = list(state.players)
    players[player - 1] = replace(players[player - 1], gold=gold)
    return replace(
        state,
        players=tuple(players),
        phase=Phase.ACTIONS,
        action_order=((player, god), (player % 5 + 1, God.APOLLO)),
        action_cursor=0,
        turn=TurnState(),
    )


def my_islands(state: GameState, player: int = ME) -> list[int]:
    return [i for i, o in state.island_owner.items() if o == player]


def free_sea_near_my_islands(state: GameState, player: int = ME) -> list[Hex]:
    cells: list[Hex] = []
    for island in my_islands(state, player):
        for tile in state.board.islands[island].tiles:
            for n in tile.neighbors():
                if n in state.board.sea and n not in state.fleets and n not in cells:
                    cells.append(n)
    return cells


def gold(state: GameState, player: int = ME) -> int:
    return state.player(player).gold


# --- flottes (Poséidon) ---------------------------------------------------------------------


def test_fleet_prices_escalate_within_a_turn() -> None:
    state = acting(God.POSEIDON)
    seas = free_sea_near_my_islands(state)
    state, _ = apply(state, RecruitFleets(ME, (seas[0],)), RNG)  # 0 PO
    assert gold(state) == 30
    state, _ = apply(state, RecruitFleets(ME, (seas[1],)), RNG)  # la 2e du tour : 1 PO
    assert gold(state) == 29
    state, events = apply(state, RecruitFleets(ME, (seas[2], seas[3])), RNG)  # 2 PO + 3 PO
    assert gold(state) == 24 and events[0].cost == 5  # type: ignore[union-attr]
    with pytest.raises(IllegalAction):  # 4 flottes par tour, pas 5
        apply(state, RecruitFleets(ME, (seas[4],)), RNG)


def test_four_fleets_in_one_action_cost_six() -> None:
    state = acting(God.POSEIDON)
    seas = free_sea_near_my_islands(state)
    state, _ = apply(state, RecruitFleets(ME, tuple(seas[:4])), RNG)
    assert gold(state) == 30 - 6 and fleets_in_play(state, ME) == 2 + 4


def test_fleet_placement_rules() -> None:
    state = acting(God.POSEIDON)
    near = free_sea_near_my_islands(state)[0]
    far = next(
        h
        for h in state.board.sea
        if h not in state.fleets and h not in free_sea_near_my_islands(state)
    )
    with pytest.raises(IllegalAction):  # pas voisine d'une île du joueur
        apply(state, RecruitFleets(ME, (far,)), RNG)
    with pytest.raises(IllegalAction):  # pas une case de mer
        apply(state, RecruitFleets(ME, (Hex(0, 1),)), RNG)
    enemy = replace(state, fleets={**state.fleets, near: (2, 1)})
    with pytest.raises(IllegalAction):  # occupée par un adversaire
        apply(enemy, RecruitFleets(ME, (near,)), RNG)
    mine = replace(state, fleets={**state.fleets, near: (ME, 2)})
    after, _ = apply(mine, RecruitFleets(ME, (near,)), RNG)  # sur ses propres flottes : permis
    assert after.fleets[near] == (ME, 3)


def test_fleet_cap_is_eight() -> None:
    state = acting(God.POSEIDON)
    seas = free_sea_near_my_islands(state)
    state = replace(state, fleets={**state.fleets, seas[0]: (ME, 6)})  # 2 + 6 = 8 en jeu
    assert fleets_in_play(state, ME) == 8
    with pytest.raises(IllegalAction):
        apply(state, RecruitFleets(ME, (seas[1],)), RNG)


def test_recruiting_needs_the_right_god_and_the_right_turn() -> None:
    state = acting(God.ARES)
    with pytest.raises(IllegalAction):
        apply(state, RecruitFleets(ME, (free_sea_near_my_islands(state)[0],)), RNG)
    state = acting(God.POSEIDON)
    with pytest.raises(IllegalAction):  # ce n'est pas au joueur 2 de jouer
        apply(state, RecruitFleets(2, (free_sea_near_my_islands(state, 2)[0],)), RNG)
    apollo = replace(state, action_order=((ME, God.APOLLO),))
    with pytest.raises(IllegalAction):
        apply(apollo, RecruitFleets(ME, (free_sea_near_my_islands(state)[0],)), RNG)


def test_not_enough_gold() -> None:
    state = acting(God.POSEIDON, gold=2)
    seas = free_sea_near_my_islands(state)
    with pytest.raises(IllegalAction):  # 0 + 1 + 2 + 3 = 6 PO pour 4 flottes
        apply(state, RecruitFleets(ME, tuple(seas[:4])), RNG)
    ok, _ = apply(state, RecruitFleets(ME, tuple(seas[:2])), RNG)  # 1 PO
    assert gold(ok) == 1


# --- troupes (Arès) -------------------------------------------------------------------------


def test_troop_prices_and_islands() -> None:
    state = acting(God.ARES)
    a, b = my_islands(state)
    state, _ = apply(state, RecruitTroops(ME, (a,)), RNG)  # gratuite
    state, _ = apply(state, RecruitTroops(ME, (a, b)), RNG)  # 2 PO + 3 PO
    assert gold(state) == 25 and troops_in_play(state, ME) == 2 + 3
    assert state.troops[a] == (ME, 3)
    with pytest.raises(IllegalAction):  # 4 troupes par tour au plus (prix 0, 2, 3, 4)
        apply(state, RecruitTroops(ME, (a, a)), RNG)
    foreign = next(i for i in state.island_owner if i not in my_islands(state))
    with pytest.raises(IllegalAction):
        apply(acting(God.ARES), RecruitTroops(ME, (foreign,)), RNG)


def test_troop_cap_is_eight() -> None:
    state = acting(God.ARES)
    island = my_islands(state)[0]
    state = replace(state, troops={**state.troops, island: (ME, 7)})  # 7 + 1 = 8
    with pytest.raises(IllegalAction):
        apply(state, RecruitTroops(ME, (island,)), RNG)
    ok, _ = apply(
        replace(state, troops={**state.troops, island: (ME, 6)}), RecruitTroops(ME, (island,)), RNG
    )
    assert troops_in_play(ok, ME) == 8


# --- Prêtres (Zeus) et Philosophes (Athéna) ---------------------------------------------------


def test_priests_one_free_one_for_four() -> None:
    state = acting(God.ZEUS)
    state, _ = apply(state, RecruitPriests(ME), RNG)
    assert state.player(ME).priests == 1 and gold(state) == 30
    state, _ = apply(state, RecruitPriests(ME), RNG)
    assert state.player(ME).priests == 2 and gold(state) == 26
    with pytest.raises(IllegalAction):
        apply(state, RecruitPriests(ME), RNG)


def test_two_priests_at_once() -> None:
    state, _ = apply(acting(God.ZEUS), RecruitPriests(ME, 2), RNG)
    assert state.player(ME).priests == 2 and gold(state) == 26


def test_philosophers_below_four() -> None:
    state, _ = apply(acting(God.ATHENA), RecruitPhilosophers(ME, 2), RNG)
    assert state.player(ME).philosophers == 2 and gold(state) == 26


def test_fourth_philosopher_becomes_a_metropolis() -> None:
    state = acting(God.ATHENA)
    players = list(state.players)
    players[ME - 1] = replace(players[ME - 1], philosophers=3)
    state = replace(state, players=tuple(players))
    island = my_islands(state)[0]
    with pytest.raises(IllegalAction):  # île de la Métropole obligatoire
        apply(state, RecruitPhilosophers(ME), RNG)
    state, events = apply(state, RecruitPhilosophers(ME, 1, (island,)), RNG)
    assert state.player(ME).philosophers == 0
    assert Building.METROPOLIS in state.buildings[island]
    assert gold(state) == 30
    assert any(type(e).__name__ == "MetropolisCreated" for e in events)


def one_island_state(size: int, buildings: tuple[Building, ...]) -> GameState:
    """Partie à 3 joueurs minuscule : une île de `size` cases au joueur 1."""
    tiles = [(10 + i, 10) for i in range(size)]
    board = make_board([(0, 0)], {1: tiles}, players=3)
    state, _ = new_game(board, random.Random(0))
    return replace(state, island_owner={1: ME}, buildings={1: buildings})


@pytest.mark.parametrize(
    ("size", "before", "after"),
    [
        (1, (Building.PORT,), (Building.METROPOLIS,)),  # la seule case est écrasée
        (2, (Building.PORT, Building.TEMPLE), (Building.METROPOLIS,)),  # deux bâtiments écrasés
        (3, (Building.PORT,) * 3, (Building.PORT, Building.METROPOLIS)),
        (4, (Building.PORT,) * 4, (Building.PORT, Building.PORT, Building.METROPOLIS)),
        (
            4,
            (Building.PORT,),
            (Building.PORT, Building.METROPOLIS),
        ),  # assez de place : rien détruit
        (3, (), (Building.METROPOLIS,)),
    ],
)
def test_metropolis_takes_two_slots_or_the_only_slot(
    size: int, before: tuple[Building, ...], after: tuple[Building, ...]
) -> None:
    state = one_island_state(size, before)
    assert place_metropolis(state, ME, 1, state.buildings)[1] == after


def test_buildings_fit_around_a_metropolis() -> None:
    three = one_island_state(3, (Building.METROPOLIS,))  # 2 emplacements pris, 1 libre
    state = replace(three, phase=Phase.ACTIONS, action_order=((ME, God.ARES),), action_cursor=0)
    state, _ = apply(state, Build(ME, 1), RNG)
    assert state.buildings[1] == (Building.METROPOLIS, Building.FORTRESS)
    with pytest.raises(IllegalAction):
        apply(state, Build(ME, 1), RNG)
    two = one_island_state(2, (Building.METROPOLIS,))  # île entièrement prise par la Métropole
    state = replace(two, phase=Phase.ACTIONS, action_order=((ME, God.ARES),), action_cursor=0)
    with pytest.raises(IllegalAction):
        apply(state, Build(ME, 1), RNG)


def test_philosophers_crush_an_existing_metropolis_when_only_one_island() -> None:
    state = acting(God.ATHENA)
    keep = my_islands(state)[0]
    owners = {i: (o if o != ME or i == keep else 0) for i, o in state.island_owner.items()}
    players = list(state.players)
    players[ME - 1] = replace(players[ME - 1], philosophers=3)
    state = replace(
        state,
        players=tuple(players),
        island_owner=owners,
        buildings={**state.buildings, keep: (Building.METROPOLIS,)},
    )
    state, _ = apply(state, RecruitPhilosophers(ME, 1, (keep,)), RNG)
    assert state.player(ME).philosophers == 0
    assert state.buildings[keep] == (Building.METROPOLIS,)  # rien n'a changé


def test_metropolis_must_go_on_an_island_without_one_when_possible() -> None:
    state = acting(God.ATHENA)
    first, _second = my_islands(state)
    players = list(state.players)
    players[ME - 1] = replace(players[ME - 1], philosophers=3)
    state = replace(
        state,
        players=tuple(players),
        buildings={**state.buildings, first: (Building.METROPOLIS,)},
    )
    with pytest.raises(IllegalAction):
        apply(state, RecruitPhilosophers(ME, 1, (first,)), RNG)


# --- construire -----------------------------------------------------------------------------


@pytest.mark.parametrize(
    ("god", "building"),
    [
        (God.POSEIDON, Building.PORT),
        (God.ARES, Building.FORTRESS),
        (God.ZEUS, Building.TEMPLE),
        (God.ATHENA, Building.UNIVERSITY),
    ],
)
def test_each_god_builds_its_own_building_for_two_gold(god: God, building: Building) -> None:
    state = acting(god)
    island = my_islands(state)[0]
    state, events = apply(state, Build(ME, island), RNG)
    assert state.buildings[island] == (building,)
    assert gold(state) == 28
    assert events[0].building is building  # type: ignore[union-attr]


def test_build_rules() -> None:
    state = acting(God.ARES)
    island = my_islands(state)[0]
    size = state.board.islands[island].size
    foreign = next(i for i in state.island_owner if i not in my_islands(state))
    with pytest.raises(IllegalAction):  # île d'un autre
        apply(state, Build(ME, foreign), RNG)
    for _ in range(size):
        state, _ = apply(state, Build(ME, island), RNG)
    with pytest.raises(IllegalAction):  # île pleine
        apply(state, Build(ME, island), RNG)
    with pytest.raises(IllegalAction):  # Apollon ne construit pas
        apply(replace(acting(God.APOLLO)), Build(ME, island), RNG)
    with pytest.raises(IllegalAction):  # trop pauvre
        apply(acting(God.ARES, gold=1), Build(ME, island), RNG)


def test_four_building_types_form_a_metropolis() -> None:
    state = acting(God.ATHENA)
    a, b = my_islands(state)
    state = replace(
        state,
        buildings={
            **state.buildings,
            a: (Building.PORT, Building.FORTRESS),
            b: (Building.TEMPLE,),
        },
    )
    with pytest.raises(IllegalAction):  # île de la Métropole obligatoire
        apply(state, Build(ME, a), RNG)
    state, events = apply(state, Build(ME, a, metropolis_island=b), RNG)
    assert state.buildings[a] == ()
    assert state.buildings[b] == (Building.METROPOLIS,)
    assert gold(state) == 28
    assert any(type(e).__name__ == "MetropolisCreated" for e in events)


def test_metropolis_island_frees_its_own_slot_first() -> None:
    state = acting(God.ATHENA)
    a, b = my_islands(state)
    size_b = state.board.islands[b].size
    full_b = (Building.TEMPLE, *([Building.PORT] * (size_b - 1)))
    state = replace(
        state,
        buildings={**state.buildings, a: (Building.FORTRESS,), b: full_b},
    )
    # 4 types réunis ; b est pleine mais perd un bâtiment
    state, _ = apply(state, Build(ME, a, metropolis_island=b), RNG)
    assert Building.METROPOLIS in state.buildings[b]
    assert len(state.buildings[b]) <= size_b


def test_turn_counters_reset_between_turns() -> None:
    state = acting(God.ARES)
    island = my_islands(state)[0]
    state, _ = apply(state, RecruitTroops(ME, (island, island)), RNG)
    assert state.turn.recruited == 2
    state, _ = apply(state, EndTurn(ME), RNG)
    assert state.turn.recruited == 0
