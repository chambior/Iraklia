import random
from dataclasses import replace

import pytest

from iraklia.cards import Building, God
from iraklia.engine import EndTurn, IllegalAction, apply, new_game
from iraklia.events import BattleStarted, IslandCaptured
from iraklia.hexgrid import Hex
from iraklia.movement import FleetStep, MoveFleets, MoveTroops
from iraklia.slots import with_metropolis
from iraklia.state import Battle, GameState, Phase, TurnState

from .boards import make_board
from .dice import Dice

RNG = random.Random(0)
ME, FOE = 1, 2

# Plateau minuscule : une rangée de mer (1..6, 0), îles aux deux bouts et au-dessus.
#   île 1 (0,0) | mer (1,0)..(6,0) | île 2 (7,0)      île 3 en (3,1)
SEA = [(x, 0) for x in range(1, 7)] + [(x, 1) for x in range(2, 5) if x != 3]
ISLANDS = {1: [(0, 0)], 2: [(7, 0)], 3: [(3, 1)]}


def h(x: int, y: int = 0) -> Hex:
    return Hex(x, y)


def setup(
    god: God,
    fleets: dict[Hex, tuple[int, int]] | None = None,
    troops: dict[int, tuple[int, int]] | None = None,
    owners: dict[int, int] | None = None,
    gold: int = 10,
    sea: list[tuple[int, int]] | None = None,
) -> GameState:
    board = make_board(sea or SEA, ISLANDS, players=3)
    state, _ = new_game(board, random.Random(0))
    players = list(state.players)
    players[ME - 1] = replace(players[ME - 1], gold=gold)
    return replace(
        state,
        players=tuple(players),
        island_owner=owners if owners is not None else {1: ME, 2: 0, 3: 0},
        fleets=fleets or {},
        troops=troops or {},
        phase=Phase.ACTIONS,
        action_order=((ME, god), (3, God.APOLLO)),
        action_cursor=0,
        turn=TurnState(),
    )


def gold(state: GameState) -> int:
    return state.player(ME).gold


def go(*cells: int) -> tuple[FleetStep, ...]:
    return tuple(FleetStep(h(x)) for x in cells)


# --- flottes ------------------------------------------------------------------------------------


def test_fleets_move_up_to_three_cells_for_one_gold() -> None:
    state = setup(God.POSEIDON, fleets={h(1): (ME, 2)})
    state, events = apply(state, MoveFleets(ME, h(1), 2, go(2, 3, 4)), RNG)
    assert state.fleets == {h(4): (ME, 2)}
    assert gold(state) == 9
    assert events[0].path == (h(2), h(3), h(4))  # type: ignore[union-attr]
    assert state.battle is None


def test_move_part_of_the_fleets_and_merge_with_friends() -> None:
    state = setup(God.POSEIDON, fleets={h(1): (ME, 3), h(2): (ME, 1)})
    state, _ = apply(state, MoveFleets(ME, h(1), 2, go(2)), RNG)
    assert state.fleets == {h(1): (ME, 1), h(2): (ME, 3)}


def test_rulebook_example_pick_up_and_drop() -> None:
    # 3 flottes rejoignent une flotte voisine (4), avancent ensemble, puis 2 restent et 2 repartent.
    state = setup(God.POSEIDON, fleets={h(1): (ME, 3), h(2): (ME, 1)})
    steps = (
        FleetStep(h(2), pickup=1),
        FleetStep(h(3)),
        FleetStep(h(4), drop=2),
    )
    state, _ = apply(state, MoveFleets(ME, h(1), 3, steps), RNG)
    assert state.fleets == {h(4): (ME, 4)}  # 4 flottes : 2 laissées + 2 arrivées au même endroit
    # variante : on laisse 2 flottes en route et les 2 autres continuent
    state = setup(God.POSEIDON, fleets={h(1): (ME, 3), h(2): (ME, 1)})
    steps = (FleetStep(h(2), pickup=1), FleetStep(h(3), drop=2), FleetStep(h(4)))
    state, _ = apply(state, MoveFleets(ME, h(1), 3, steps), RNG)
    assert state.fleets == {h(3): (ME, 2), h(4): (ME, 2)}


def test_all_fleets_dropped_ends_the_movement() -> None:
    state = setup(God.POSEIDON, fleets={h(1): (ME, 1)})
    state, _ = apply(state, MoveFleets(ME, h(1), 1, (FleetStep(h(2), drop=1),)), RNG)
    assert state.fleets == {h(2): (ME, 1)}
    start = setup(God.POSEIDON, fleets={h(1): (ME, 1)})
    with pytest.raises(IllegalAction):  # plus rien à déplacer pour le pas suivant
        apply(start, MoveFleets(ME, h(1), 1, (FleetStep(h(2), drop=1), FleetStep(h(3)))), RNG)


@pytest.mark.parametrize(
    "steps",
    [
        go(2, 3, 4, 5),  # 4 cases : trop
        (),  # aucun pas
        go(3),  # pas voisine
        (FleetStep(h(0)),),  # île
        (FleetStep(h(2), pickup=1),),  # rien à ramasser
        (FleetStep(h(2), drop=2),),  # on ne laisse pas plus que le groupe
    ],
)
def test_illegal_fleet_moves(steps: tuple[FleetStep, ...]) -> None:
    state = setup(God.POSEIDON, fleets={h(1): (ME, 1)})
    with pytest.raises(IllegalAction):
        apply(state, MoveFleets(ME, h(1), 1, steps), RNG)


def test_fleet_move_preconditions() -> None:
    state = setup(God.POSEIDON, fleets={h(1): (ME, 1), h(5): (FOE, 1)})
    with pytest.raises(IllegalAction):  # pas assez de flottes
        apply(state, MoveFleets(ME, h(1), 2, go(2)), RNG)
    with pytest.raises(IllegalAction):  # flotte adverse
        apply(state, MoveFleets(ME, h(5), 1, go(4)), RNG)
    with pytest.raises(IllegalAction):  # rien à l'origine
        apply(state, MoveFleets(ME, h(3), 1, go(2)), RNG)
    with pytest.raises(IllegalAction):  # mauvais dieu
        apply(replace(state, action_order=((ME, God.ARES),)), MoveFleets(ME, h(1), 1, go(2)), RNG)
    with pytest.raises(IllegalAction):  # trop pauvre
        apply(
            setup(God.POSEIDON, fleets={h(1): (ME, 1)}, gold=0), MoveFleets(ME, h(1), 1, go(2)), RNG
        )


def test_entering_an_enemy_fleet_stops_the_movement_and_starts_a_battle() -> None:
    state = setup(God.POSEIDON, fleets={h(1): (ME, 2), h(3): (FOE, 1)})
    state, events = apply(state, MoveFleets(ME, h(1), 2, go(2, 3)), Dice(0, 3))
    assert state.battle == Battle("sea", h(3), ME, 1, FOE, deciding=FOE)  # 1er assaut perdu
    assert state.fleets == {h(3): (FOE, 1)}  # le défenseur tient la case, les attaquants attendent
    assert BattleStarted("sea", h(3), ME, 2, FOE) in events
    with pytest.raises(IllegalAction):  # tant que le combat n'est pas résolu : plus d'actions
        apply(state, EndTurn(ME), RNG)


def test_cannot_move_through_an_enemy_fleet() -> None:
    state = setup(God.POSEIDON, fleets={h(1): (ME, 2), h(3): (FOE, 1)})
    with pytest.raises(IllegalAction):
        apply(state, MoveFleets(ME, h(1), 2, go(2, 3, 4)), RNG)
    ok = setup(God.POSEIDON, fleets={h(1): (ME, 2), h(3): (FOE, 1)})
    with pytest.raises(IllegalAction):  # ni ramasser ni déposer en entrant au combat
        apply(ok, MoveFleets(ME, h(1), 2, (FleetStep(h(2)), FleetStep(h(3), drop=1))), RNG)


# --- troupes -----------------------------------------------------------------------------------

CHAIN = {h(x): (ME, 1) for x in range(1, 7)}  # des flottes amies de l'île 1 à l'île 2


def test_troops_cross_a_chain_of_friendly_fleets_and_capture_an_empty_island() -> None:
    state = setup(God.ARES, fleets=CHAIN, troops={1: (ME, 3)})
    state, events = apply(state, MoveTroops(ME, 1, 2, 2), RNG)
    assert state.troops == {1: (ME, 1), 2: (ME, 2)}
    assert state.island_owner[2] == ME  # prise sans combat
    assert IslandCaptured(ME, 2) in events
    assert gold(state) == 9 and state.battle is None


def test_capture_ignores_a_fortress() -> None:
    state = setup(God.ARES, fleets=CHAIN, troops={1: (ME, 1)})
    state = replace(state, buildings={**state.buildings, 2: (Building.FORTRESS,)})
    state, _ = apply(state, MoveTroops(ME, 1, 2, 1), RNG)
    assert state.island_owner[2] == ME and state.battle is None
    assert state.buildings[2] == (Building.FORTRESS,)  # les bâtiments suivent l'île


def test_leaving_the_starting_island_empty_keeps_it() -> None:
    state = setup(God.ARES, fleets=CHAIN, troops={1: (ME, 1)})
    state, _ = apply(state, MoveTroops(ME, 1, 2, 1), RNG)
    assert 1 not in state.troops and state.island_owner[1] == ME


def test_troops_join_friendly_troops() -> None:
    state = setup(
        God.ARES, fleets=CHAIN, troops={1: (ME, 2), 2: (ME, 1)}, owners={1: ME, 2: ME, 3: 0}
    )
    state, events = apply(state, MoveTroops(ME, 1, 2, 2), RNG)
    assert state.troops == {2: (ME, 3)}
    assert not any(isinstance(e, IslandCaptured) for e in events)


def test_troops_need_a_chain() -> None:
    broken = {h(x): (ME, 1) for x in (1, 2, 4, 5, 6)}  # trou en (3, 0)
    state = setup(God.ARES, fleets=broken, troops={1: (ME, 2)})
    with pytest.raises(IllegalAction):
        apply(state, MoveTroops(ME, 1, 2, 1), RNG)
    enemy_chain = {h(x): (FOE, 1) for x in range(1, 7)}  # flottes adverses : ne comptent pas
    state = setup(God.ARES, fleets=enemy_chain, troops={1: (ME, 2)})
    with pytest.raises(IllegalAction):
        apply(state, MoveTroops(ME, 1, 2, 1), RNG)


def test_landing_on_enemy_troops_starts_a_land_battle() -> None:
    state = setup(
        God.ARES,
        fleets=CHAIN,
        troops={1: (ME, 3), 2: (FOE, 2), 3: (FOE, 1)},
        owners={1: ME, 2: FOE, 3: FOE},
    )
    state, events = apply(state, MoveTroops(ME, 1, 2, 2), Dice(0, 3))
    assert state.battle == Battle(
        "land", 2, ME, 1, FOE, deciding=ME
    )  # le défenseur n'a pas de retraite
    assert state.troops == {1: (ME, 1), 2: (FOE, 2), 3: (FOE, 1)}
    assert BattleStarted("land", 2, ME, 2, FOE) in events


def test_cannot_attack_the_last_island_of_a_player() -> None:
    state = setup(
        God.ARES, fleets=CHAIN, troops={1: (ME, 3), 2: (FOE, 1)}, owners={1: ME, 2: FOE, 3: 0}
    )
    with pytest.raises(IllegalAction):
        apply(state, MoveTroops(ME, 1, 2, 2), RNG)
    # sans troupes défendant, même interdiction (ce serait quand même une conquête)
    empty = replace(state, troops={1: (ME, 3)})
    with pytest.raises(IllegalAction):
        apply(empty, MoveTroops(ME, 1, 2, 2), RNG)


def test_last_island_may_be_attacked_when_it_wins_the_game() -> None:
    state = setup(
        God.ARES, fleets=CHAIN, troops={1: (ME, 3), 2: (FOE, 1)}, owners={1: ME, 2: FOE, 3: 0}
    )
    # J'ai déjà une Métropole et l'île visée en a une : la conquête me donne 2 Métropoles.
    buildings = dict(state.buildings)
    buildings[1] = with_metropolis(buildings[1])
    buildings[2] = with_metropolis(buildings[2])
    state = replace(state, buildings=buildings)
    state, _ = apply(state, MoveTroops(ME, 1, 2, 2), Dice(0, 3))
    assert state.battle is not None
    # une Métropole seule chez moi, aucune chez l'adversaire : interdit
    no_gain = replace(
        state, battle=None, buildings={**buildings, 2: state.board.islands[2].size * (None,)}
    )
    with pytest.raises(IllegalAction):
        apply(no_gain, MoveTroops(ME, 1, 2, 1), RNG)


def test_a_player_with_several_islands_can_be_attacked() -> None:
    state = setup(
        God.ARES,
        fleets=CHAIN,
        troops={1: (ME, 3), 2: (FOE, 1)},
        owners={1: ME, 2: FOE, 3: FOE},
    )
    state, _ = apply(state, MoveTroops(ME, 1, 2, 2), Dice(0, 3))
    assert state.battle is not None


def test_troop_move_preconditions() -> None:
    state = setup(God.ARES, fleets=CHAIN, troops={1: (ME, 1)})
    with pytest.raises(IllegalAction):
        apply(state, MoveTroops(ME, 1, 2, 2), RNG)  # pas assez de troupes
    with pytest.raises(IllegalAction):
        apply(state, MoveTroops(ME, 1, 1, 1), RNG)  # même île
    with pytest.raises(IllegalAction):
        apply(state, MoveTroops(ME, 2, 1, 1), RNG)  # pas de troupes sur l'île de départ
    with pytest.raises(IllegalAction):
        apply(state, MoveTroops(ME, 1, 9, 1), RNG)  # île inconnue
    with pytest.raises(IllegalAction):
        apply(replace(state, action_order=((ME, God.POSEIDON),)), MoveTroops(ME, 1, 2, 1), RNG)
    with pytest.raises(IllegalAction):
        apply(
            setup(God.ARES, fleets=CHAIN, troops={1: (ME, 1)}, gold=0), MoveTroops(ME, 1, 2, 1), RNG
        )
