from dataclasses import replace

import pytest

from iraklia.cards import Building, God
from iraklia.combat import DICE, Retreat, Stand, defense_bonus, valid_retreats
from iraklia.engine import EndTurn, IllegalAction, apply
from iraklia.events import AssaultResolved, BattleEnded, Event, RetreatOffered
from iraklia.hexgrid import Hex
from iraklia.movement import FleetStep, MoveFleets, MoveTroops
from iraklia.state import Battle, GameState

from .dice import Dice
from .test_movement import CHAIN, FOE, ME, h, setup


def test_dice_faces() -> None:
    assert sorted(DICE) == [0, 1, 1, 2, 2, 3]


def sea_battle(
    *rolls: int, attackers: int = 2, defenders: int = 1
) -> tuple[GameState, list[Event]]:
    state = setup(God.POSEIDON, fleets={h(1): (ME, attackers), h(3): (FOE, defenders)})
    steps = (FleetStep(h(2)), FleetStep(h(3)))
    return apply(state, MoveFleets(ME, h(1), attackers, steps), Dice(*rolls))


def test_attacker_wins_by_elimination_and_takes_the_cell() -> None:
    state, events = sea_battle(3, 0)  # 3+2 contre 0+1 : le défenseur perd sa flotte
    assert state.battle is None
    assert state.fleets == {h(3): (ME, 2)}
    assert any(isinstance(e, BattleEnded) and e.winner == ME for e in events)


def test_a_tie_costs_both_sides_one_unit() -> None:
    state, events = sea_battle(0, 1, attackers=2, defenders=1)  # 2 contre 2
    assault = next(e for e in events if isinstance(e, AssaultResolved))
    assert (assault.attackers_left, assault.defenders_left) == (1, 0)
    # Effectifs avant l'assaut, pour l'affichage du détail : 2 contre 1, dés 0 et 1.
    assert (assault.attackers_before, assault.defenders_before) == (2, 1)
    assert (assault.attacker, assault.defender) == (ME, 2)
    assert state.battle is None  # défenseur anéanti, l'attaquant restant prend la case
    assert state.fleets == {h(3): (ME, 1)}


def test_mutual_annihilation_leaves_the_cell_empty() -> None:
    state, events = sea_battle(0, 0, attackers=1, defenders=1)  # égalité 1 contre 1
    assert state.battle is None and state.fleets == {}
    assert any(isinstance(e, BattleEnded) and e.winner is None for e in events)


def test_defender_wins_when_the_attacker_is_wiped_out() -> None:
    state, events = sea_battle(0, 3, attackers=1, defenders=1)
    assert state.battle is None
    assert state.fleets == {h(3): (FOE, 1)}
    assert any(isinstance(e, BattleEnded) and e.winner == FOE for e in events)


def test_defender_is_offered_the_retreat_first() -> None:
    state, events = sea_battle(0, 3)  # l'attaquant perd 1 et reste 1
    assert state.battle is not None and state.battle.deciding == FOE
    assert any(isinstance(e, RetreatOffered) and e.player == FOE for e in events)
    with pytest.raises(IllegalAction):  # personne d'autre ne joue
        apply(state, EndTurn(ME), Dice())
    with pytest.raises(IllegalAction):
        apply(state, Stand(ME), Dice())


def test_defender_retreats_and_the_attacker_takes_the_cell() -> None:
    state, _ = sea_battle(0, 3)
    state, events = apply(state, Retreat(FOE, h(4)), Dice())
    assert state.battle is None
    assert state.fleets == {h(3): (ME, 1), h(4): (FOE, 1)}
    assert any(isinstance(e, BattleEnded) and e.how == "retreat" and e.winner == ME for e in events)


def test_illegal_retreat_destination() -> None:
    state, _ = sea_battle(0, 3)
    with pytest.raises(IllegalAction):
        apply(state, Retreat(FOE, h(9)), Dice())  # trop loin


def test_both_stand_then_a_new_assault_is_fought() -> None:
    state, _ = sea_battle(0, 3)
    state, events = apply(state, Stand(FOE), Dice())
    assert state.battle is not None and state.battle.deciding == ME
    state, events = apply(state, Stand(ME), Dice(3, 0))  # l'attaquant gagne l'assaut suivant
    assert state.battle is None
    assert state.fleets == {h(3): (ME, 1)}
    assert any(isinstance(e, AssaultResolved) for e in events)


def test_attacker_retreat_gives_the_cell_to_the_defender() -> None:
    state, _ = sea_battle(0, 3)
    state, _ = apply(state, Stand(FOE), Dice())
    state, events = apply(state, Retreat(ME, h(2)), Dice())
    assert state.battle is None
    assert state.fleets == {h(3): (FOE, 1), h(2): (ME, 1)}
    assert any(isinstance(e, BattleEnded) and e.winner == FOE for e in events)


def test_port_gives_the_defender_a_bonus_at_sea() -> None:
    state = setup(God.POSEIDON, fleets={h(3): (FOE, 1)}, owners={1: ME, 2: 0, 3: FOE})
    state = replace(state, buildings={**state.buildings, 3: (Building.PORT,)})
    battle = Battle("sea", h(3, 0), ME, 1, FOE)
    assert defense_bonus(state, replace(battle, where=h(3, 0))) == 1  # île 3 en (3,1) voisine
    assert defense_bonus(state, replace(battle, where=h(6, 0))) == 0


def test_fortress_gives_the_defender_a_bonus_on_land() -> None:
    state = setup(God.ARES, owners={1: ME, 2: FOE, 3: 0})
    state = replace(state, buildings={**state.buildings, 2: (Building.FORTRESS,)})
    assert defense_bonus(state, Battle("land", 2, ME, 1, FOE)) == 1
    assert defense_bonus(state, Battle("land", 1, FOE, 1, ME)) == 0


def test_land_battle_victory_takes_the_island_and_its_buildings() -> None:
    state = setup(
        God.ARES,
        fleets=CHAIN,
        troops={1: (ME, 3), 2: (FOE, 1), 3: (FOE, 1)},
        owners={1: ME, 2: FOE, 3: FOE},
    )
    state = replace(state, buildings={**state.buildings, 2: (Building.PORT,)})
    state, _ = apply(state, MoveTroops(ME, 1, 2, 3), Dice(3, 0))
    assert state.battle is None
    assert state.island_owner[2] == ME
    assert state.troops[2] == (ME, 3)
    assert state.buildings[2] == (Building.PORT,)


def test_land_retreat_goes_to_a_reachable_own_island() -> None:
    state = setup(
        God.ARES,
        fleets=CHAIN,
        troops={1: (ME, 3), 2: (FOE, 2)},
        owners={1: ME, 2: FOE, 3: FOE},
    )
    state, _ = apply(state, MoveTroops(ME, 1, 2, 3), Dice(0, 3))
    battle = state.battle
    assert battle is not None
    assert valid_retreats(state, battle, ME) == [1]
    state, _ = apply(state, Retreat(ME, 1), Dice())
    assert state.battle is None and state.island_owner[2] == FOE
    assert state.troops == {1: (ME, 2), 2: (FOE, 2)}  # un attaquant a été perdu au 1er assaut


def test_no_retreat_means_the_fight_goes_on_automatically() -> None:
    # défenseur isolé et attaquant sans île où se replier : on enchaîne jusqu'au bout
    state = setup(
        God.ARES,
        fleets=CHAIN,
        troops={1: (ME, 1), 2: (FOE, 1), 3: (FOE, 1)},
        owners={1: ME, 2: FOE, 3: FOE},
    )
    state = replace(state, island_owner={1: ME, 2: FOE, 3: FOE})
    state, _ = apply(state, MoveTroops(ME, 1, 2, 1), Dice(3, 0))
    assert state.battle is None


def test_sea_retreat_never_goes_to_a_cell_where_no_fleet_may_stop() -> None:
    """Livret : zone adjacente vide ou contrôlée ; le Kraken interdit sa case à toute flotte."""
    from dataclasses import replace

    state, _ = sea_battle(0, 3)  # l'attaquant perd 1, le défenseur doit décider
    battle = state.battle
    assert battle is not None
    options = valid_retreats(state, battle, FOE)
    assert options
    cell = options[0]
    assert isinstance(cell, Hex)
    blocked = replace(state, kraken=cell)
    assert cell not in valid_retreats(blocked, battle, FOE)
