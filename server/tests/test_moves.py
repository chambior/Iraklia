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
from iraklia.slots import Slots, empty_slots
from iraklia.state import GameState, Phase, TurnState

from .boards import make_board
from .dice import Dice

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


def lay(state: GameState, island: int, placed: dict[int, Building]) -> Slots:
    """Emplacements d'une île avec les bâtiments donnés (emplacement -> bâtiment)."""
    slots = list(empty_slots(state.board.islands[island].size))
    for slot, building in placed.items():
        slots[slot] = building
    return tuple(slots)


def with_slots(state: GameState, island: int, placed: dict[int, Building]) -> GameState:
    return replace(state, buildings={**state.buildings, island: lay(state, island, placed)})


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
    assert state.buildings[island][0] is Building.METROPOLIS
    assert gold(state) == 30
    assert any(type(e).__name__ == "MetropolisCreated" for e in events)


def one_island_state(size: int, slots: Slots) -> GameState:
    """Partie à 3 joueurs minuscule : une île de `size` cases au joueur 1."""
    tiles = [(10 + i, 10) for i in range(size)]
    board = make_board([(0, 0)], {1: tiles}, players=3)
    state, _ = new_game(board, random.Random(0))
    return replace(state, island_owner={1: ME}, buildings={1: slots})


P, T, F, U, M = (
    Building.PORT,
    Building.TEMPLE,
    Building.FORTRESS,
    Building.UNIVERSITY,
    Building.METROPOLIS,
)


@pytest.mark.parametrize(
    ("before", "after"),
    [
        ((P,), (M,)),  # île d'une case : la seule case est écrasée
        ((P, T), (M, None)),  # île de 2 cases : les deux emplacements sont écrasés
        ((P, T, F), (M, None, F)),
        ((P, T, F, U), (M, None, F, U)),  # seuls les emplacements 0 et 1 disparaissent
        ((None, None, P, T), (M, None, P, T)),  # rien d'écrasé s'ils sont libres
        ((None, P, None), (M, None, None)),
    ],
)
def test_metropolis_crushes_slots_zero_and_one(before: Slots, after: Slots) -> None:
    state = one_island_state(len(before), before)
    assert place_metropolis(state, ME, 1, state.buildings)[1] == after


def test_slots_next_to_a_metropolis() -> None:
    state = one_island_state(3, (M, None, None))  # emplacements 0 et 1 pris, le 2 est libre
    state = replace(state, phase=Phase.ACTIONS, action_order=((ME, God.ARES),), action_cursor=0)
    with pytest.raises(IllegalAction):
        apply(state, Build(ME, 1, 1), RNG)  # emplacement 1 bloqué par la Métropole
    with pytest.raises(IllegalAction):
        apply(state, Build(ME, 1, 0), RNG)  # emplacement 0 occupé
    state, _ = apply(state, Build(ME, 1, 2), RNG)
    assert state.buildings[1] == (M, None, F)
    small = one_island_state(2, (M, None))  # île de 2 cases : entièrement prise
    small = replace(small, phase=Phase.ACTIONS, action_order=((ME, God.ARES),), action_cursor=0)
    for slot in (0, 1):
        with pytest.raises(IllegalAction):
            apply(small, Build(ME, 1, slot), RNG)


def test_philosophers_crush_an_existing_metropolis_when_only_one_island() -> None:
    state = acting(God.ATHENA)
    keep = my_islands(state)[0]
    owners = {i: (o if o != ME or i == keep else 0) for i, o in state.island_owner.items()}
    players = list(state.players)
    players[ME - 1] = replace(players[ME - 1], philosophers=3)
    state = replace(state, players=tuple(players), island_owner=owners)
    state = with_slots(state, keep, {0: Building.METROPOLIS})
    before = state.buildings[keep]
    state, _ = apply(state, RecruitPhilosophers(ME, 1, (keep,)), RNG)
    assert state.player(ME).philosophers == 0
    assert state.buildings[keep] == before  # rien n'a changé


def test_metropolis_must_go_on_an_island_without_one_when_possible() -> None:
    state = acting(God.ATHENA)
    first = my_islands(state)[0]
    players = list(state.players)
    players[ME - 1] = replace(players[ME - 1], philosophers=3)
    state = replace(state, players=tuple(players))
    state = with_slots(state, first, {0: Building.METROPOLIS})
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
    state, events = apply(state, Build(ME, island, 1), RNG)
    assert state.buildings[island][1] is building and state.buildings[island][0] is None
    assert gold(state) == 28
    assert events[0].building is building  # type: ignore[union-attr]
    assert events[0].slot == 1  # type: ignore[union-attr]


def test_build_rules() -> None:
    state = acting(God.ARES)
    island = my_islands(state)[0]
    size = state.board.islands[island].size
    foreign = next(i for i in state.island_owner if i not in my_islands(state))
    with pytest.raises(IllegalAction):  # île d'un autre
        apply(state, Build(ME, foreign, 0), RNG)
    with pytest.raises(IllegalAction):  # emplacement inexistant
        apply(state, Build(ME, island, size), RNG)
    with pytest.raises(IllegalAction):
        apply(state, Build(ME, island, -1), RNG)
    state, _ = apply(state, Build(ME, island, 0), RNG)
    with pytest.raises(IllegalAction):  # emplacement déjà pris
        apply(state, Build(ME, island, 0), RNG)
    with pytest.raises(IllegalAction):  # Apollon ne construit pas
        apply(acting(God.APOLLO), Build(ME, island, 0), RNG)
    with pytest.raises(IllegalAction):  # trop pauvre
        apply(acting(God.ARES, gold=1), Build(ME, island, 0), RNG)


def big_and_small(state: GameState) -> tuple[int, int]:
    islands = sorted(my_islands(state), key=lambda i: state.board.islands[i].size, reverse=True)
    return islands[0], islands[1]


def test_four_building_types_form_a_metropolis() -> None:
    state = acting(God.ATHENA)
    a, b = big_and_small(state)  # tailles 3 et 2 sur la carte à 5 joueurs
    state = with_slots(with_slots(state, a, {1: P, 2: F}), b, {1: T})
    with pytest.raises(IllegalAction):  # île de la Métropole obligatoire
        apply(state, Build(ME, a, 0), RNG)
    state, events = apply(state, Build(ME, a, 0, metropolis_island=b), RNG)
    assert state.buildings[a] == (None, None, None)  # un bâtiment de chaque type retiré
    assert state.buildings[b] == (M, None)
    assert gold(state) == 28
    assert any(type(e).__name__ == "MetropolisCreated" for e in events)


def test_player_chooses_which_duplicate_buildings_to_remove() -> None:
    state = acting(God.ATHENA)
    a, b = big_and_small(state)
    state = with_slots(with_slots(state, a, {0: P, 2: P}), b, {0: F, 1: T})
    attempt = Build(ME, a, 1, metropolis_island=a)  # deux Ports : il faut préciser
    with pytest.raises(IllegalAction):
        apply(state, attempt, RNG)
    wrong = replace(
        attempt, remove=((a, 0), (a, 2), (b, 0), (b, 1))
    )  # deux Ports, pas d'Université
    with pytest.raises(IllegalAction):
        apply(state, wrong, RNG)
    right = replace(attempt, remove=((a, 0), (b, 0), (b, 1), (a, 1)))
    state, _ = apply(state, right, RNG)
    assert state.buildings[a] == (M, None, P)  # le second Port a survécu
    assert state.buildings[b] == (None, None)


def test_remove_is_refused_when_no_metropolis_is_formed() -> None:
    state = acting(God.ATHENA)
    a = my_islands(state)[0]
    with pytest.raises(IllegalAction):
        apply(state, Build(ME, a, 0, remove=((a, 1),)), RNG)


def test_turn_counters_reset_between_turns() -> None:
    state = acting(God.ARES)
    island = my_islands(state)[0]
    state, _ = apply(state, RecruitTroops(ME, (island, island)), RNG)
    assert state.turn.recruited == 2
    state, _ = apply(state, EndTurn(ME), RNG)
    assert state.turn.recruited == 0


def test_recruiting_on_an_enemy_sea_attacks_with_all_new_fleets() -> None:
    """Poséidon peut recruter sur une mer adverse : les flottes arrivent ensemble et attaquent."""
    from iraklia.events import BattleStarted

    state = acting(God.POSEIDON)
    near = free_sea_near_my_islands(state)[0]
    enemy = replace(state, fleets={**state.fleets, near: (2, 1)})
    after, events = apply(enemy, RecruitFleets(ME, (near, near)), Dice(3, 0, 3, 0))
    started = [e for e in events if isinstance(e, BattleStarted)]
    assert started and started[0].attackers == 2 and started[0].defender == 2
    # Le combat est engagé : les flottes ne sont posées qu'à la victoire (elles sont payées).
    assert after.player(ME).gold == enemy.player(ME).gold - 1  # 1re gratuite, 2e à 1 PO
    assert after.battle is not None or after.fleets.get(near, (0, 0))[0] in (ME, 2)


def test_attack_by_recruiting_hits_one_sea_only() -> None:
    state = acting(God.POSEIDON)
    seas = free_sea_near_my_islands(state)
    enemy = replace(state, fleets={**state.fleets, seas[0]: (2, 1)})
    with pytest.raises(IllegalAction):
        apply(enemy, RecruitFleets(ME, (seas[0], seas[1])), RNG)
