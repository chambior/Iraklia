import random
from dataclasses import replace

import pytest

from iraklia.cards import Building, Creature, God
from iraklia.creatures import (
    BuyCreature,
    ChimeraEffect,
    CyclopsEffect,
    DryadEffect,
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
from iraklia.cycle import income
from iraklia.engine import IllegalAction, apply
from iraklia.movement import FleetStep, MoveFleets
from iraklia.slots import Slots
from iraklia.state import GameState

from .dice import Dice
from .test_movement import CHAIN, FOE, ME, go, h, setup

RNG = random.Random(1)


def with_track(state: GameState, *cards: Creature | None) -> GameState:
    track = (*cards, *([None] * (3 - len(cards))))
    return replace(state, creature_track=track)


def stage(creature: Creature, god: God = God.ARES, slot: int = 0, **kw) -> GameState:  # type: ignore[no-untyped-def]
    state = setup(god, **kw)
    track: list[Creature | None] = [None, None, None]
    track[slot] = creature
    return replace(state, creature_track=tuple(track))


def buy(state: GameState, effect, slot: int = 0, rng: random.Random = RNG):  # type: ignore[no-untyped-def]
    return apply(state, BuyCreature(ME, slot, effect), rng)


def set_player(state: GameState, player: int, **kw: int) -> GameState:
    players = list(state.players)
    players[player - 1] = replace(players[player - 1], **kw)
    return replace(state, players=tuple(players))


# --- achat ----------------------------------------------------------------------------------


def test_cost_follows_the_track_and_the_card_is_discarded() -> None:
    for slot, price in enumerate((4, 3, 2)):
        state = stage(Creature.FATES, slot=slot, gold=10)
        out, events = buy(state, FatesEffect(), slot)
        assert state.player(ME).gold - out.player(ME).gold == price - 0  # revenu 0 sans île riche
        assert out.creature_track[slot] is None
        assert Creature.FATES in out.creature_discard


def test_temples_discount_but_never_below_one_gold() -> None:
    state = stage(Creature.FATES, gold=10)
    state = replace(state, buildings={**state.buildings, 1: (Building.TEMPLE,)})
    assert creature_cost(state, ME, 0) == 3
    many = replace(state, buildings={**state.buildings, 1: (Building.TEMPLE,) * 1})
    heavy = replace(many, turn=replace(many.turn, temple_discount_used=0))
    assert creature_cost(heavy, ME, 2) == 1  # 2 PO - 1 Temple, jamais moins de 1
    three = stage(Creature.FATES, slot=2, gold=10)
    three = replace(three, buildings={**three.buildings, 1: (Building.TEMPLE,)})
    assert creature_cost(three, ME, 2) == 1


def test_temple_discount_is_shared_between_purchases_of_a_turn() -> None:
    state = stage(Creature.FATES, gold=20)
    state = replace(state, buildings={**state.buildings, 1: (Building.TEMPLE,)})
    state = with_track(state, Creature.FATES, Creature.FATES, None)
    state, _ = buy(state, FatesEffect(), 0)  # 4 - 1 = 3
    assert state.turn.temple_discount_used == 1
    assert creature_cost(state, ME, 1) == 3  # la réduction est consommée


def test_cannot_buy_with_apollo_or_without_gold_or_with_wrong_params() -> None:
    state = stage(Creature.FATES, god=God.APOLLO, gold=10)
    with pytest.raises(IllegalAction):
        buy(state, FatesEffect())
    with pytest.raises(IllegalAction):
        buy(stage(Creature.FATES, gold=3), FatesEffect())
    with pytest.raises(IllegalAction):
        buy(stage(Creature.FATES, gold=10), HarpyEffect(1))
    with pytest.raises(IllegalAction):
        buy(stage(Creature.FATES, gold=10), FatesEffect(), slot=1)  # case vide


def test_several_creatures_in_one_turn() -> None:
    state = stage(Creature.FATES, gold=20)
    state = with_track(state, Creature.FATES, Creature.FATES, None)
    state, _ = buy(state, FatesEffect(), 0)
    state, _ = buy(state, FatesEffect(), 1)
    assert state.creature_discard.count(Creature.FATES) == 2


def test_zeus_replaces_a_visible_creature_for_one_gold() -> None:
    state = stage(Creature.FATES, god=God.ZEUS, gold=5)
    state = replace(state, creature_draw=(Creature.GIANT,))
    out, _ = apply(state, ReplaceCreature(ME, 0), RNG)
    assert out.creature_track[0] is Creature.GIANT
    assert out.creature_discard == (Creature.FATES,)
    assert out.player(ME).gold == 4
    with pytest.raises(IllegalAction):
        apply(stage(Creature.FATES, god=God.ARES), ReplaceCreature(ME, 0), RNG)


# --- effets ---------------------------------------------------------------------------------


def test_siren_takes_an_isolated_enemy_fleet() -> None:
    state = stage(Creature.SIREN, fleets={h(3): (FOE, 1)}, gold=10)
    out, _ = buy(state, SirenEffect(h(3)))
    assert out.fleets == {h(3): (ME, 1)}
    with pytest.raises(IllegalAction):  # flotte non isolée
        buy(stage(Creature.SIREN, fleets={h(3): (FOE, 2)}, gold=10), SirenEffect(h(3)))


def test_siren_with_empty_reserve_takes_a_fleet_elsewhere() -> None:
    mine = {h(x): (ME, 1) for x in range(1, 3)} | {h(4): (ME, 6)}  # 8 flottes en jeu
    state = stage(Creature.SIREN, fleets={**mine, h(3): (FOE, 1)}, gold=10)
    with pytest.raises(IllegalAction):
        buy(state, SirenEffect(h(3)))
    out, _ = buy(state, SirenEffect(h(3), take_from=h(1)))
    assert h(1) not in out.fleets and out.fleets[h(3)] == (ME, 1)


def test_pegasus_lands_without_a_chain_of_fleets() -> None:
    state = stage(Creature.PEGASUS, troops={1: (ME, 2)}, gold=10)
    out, _ = buy(state, PegasusEffect(1, 2, 2))
    assert out.troops == {2: (ME, 2)} and out.island_owner[2] == ME


def test_giant_destroys_a_building_but_not_a_metropolis() -> None:
    state = stage(Creature.GIANT, gold=10)
    state = replace(state, buildings={**state.buildings, 2: (Building.FORTRESS,)})
    out, _ = buy(state, GiantEffect(2, 0))
    assert out.buildings[2] == (None,)
    metro = replace(state, buildings={**state.buildings, 2: (Building.METROPOLIS,)})
    with pytest.raises(IllegalAction):
        buy(metro, GiantEffect(2, 0))
    with pytest.raises(IllegalAction):
        buy(stage(Creature.GIANT, gold=10), GiantEffect(2, 0))  # rien à détruire


def test_cyclops_replaces_a_building_and_can_complete_a_metropolis() -> None:
    state = stage(Creature.CYCLOPS, gold=10, owners={1: ME, 2: ME, 3: ME})
    full: dict[int, Slots] = {
        1: (Building.PORT, Building.FORTRESS),
        2: (Building.TEMPLE,),
        3: (Building.FORTRESS,),
    }
    state = replace(state, buildings=full)
    with pytest.raises(IllegalAction):  # remplacer par le même type
        buy(state, CyclopsEffect(3, 0, Building.FORTRESS))
    out, _ = buy(state, CyclopsEffect(3, 0, Building.UNIVERSITY, metropolis_island=1))
    assert out.buildings[1] == (Building.METROPOLIS, None)  # 4 types réunis : Métropole
    assert out.buildings[2] == (None,) and out.buildings[3] == (None,)
    two_types = replace(state, buildings={**full, 2: (Building.PORT,)})
    out, _ = buy(two_types, CyclopsEffect(3, 0, Building.TEMPLE))
    assert out.buildings[3] == (Building.TEMPLE,)


def test_sphinx_resells_units_at_two_gold_each() -> None:
    state = stage(
        Creature.SPHINX,
        fleets={h(1): (ME, 2)},
        troops={1: (ME, 1)},
        gold=10,
    )
    state = set_player(state, ME, priests=2, philosophers=1)
    out, _ = buy(state, SphinxEffect(fleets=(h(1),), troops=(1,), priests=2, philosophers=1))
    assert out.player(ME).gold == 10 - 4 + 2 * 5
    assert out.fleets == {h(1): (ME, 1)} and out.troops == {}
    assert (out.player(ME).priests, out.player(ME).philosophers) == (0, 0)
    with pytest.raises(IllegalAction):
        buy(state, SphinxEffect(priests=3))


def test_harpy_removes_an_enemy_troop() -> None:
    state = stage(Creature.HARPY, troops={2: (FOE, 2)}, gold=10)
    out, _ = buy(state, HarpyEffect(2))
    assert out.troops == {2: (FOE, 1)}
    with pytest.raises(IllegalAction):
        buy(stage(Creature.HARPY, troops={1: (ME, 1)}, gold=10), HarpyEffect(1))


def test_griffin_steals_half_the_gold() -> None:
    state = set_player(stage(Creature.GRIFFIN, gold=10), FOE, gold=7)
    out, events = buy(state, GriffinEffect(FOE))
    assert out.player(FOE).gold == 4 and out.player(ME).gold == 10 - 4 + 3
    assert any("fortune" in getattr(e, "detail", "") for e in events)
    with pytest.raises(IllegalAction):
        buy(state, GriffinEffect(ME))


def test_fates_pay_the_income_again() -> None:
    state = stage(Creature.FATES, gold=10, owners={1: ME, 2: ME, 3: 0})
    state = replace(state, extra_prosperity={1: 2})
    expected = income(state, ME)
    assert expected >= 2
    out, _ = buy(state, FatesEffect())
    assert out.player(ME).gold == 10 - 4 + expected


def test_satyr_and_dryad_steal_a_philosopher_and_a_priest() -> None:
    state = set_player(stage(Creature.SATYR, gold=10), FOE, philosophers=1, priests=1)
    out, _ = buy(state, SatyrEffect(FOE))
    assert out.player(FOE).philosophers == 0 and out.player(ME).philosophers == 1
    out, _ = buy(replace(state, creature_track=(Creature.DRYAD, None, None)), DryadEffect(FOE))
    assert out.player(FOE).priests == 0 and out.player(ME).priests == 1
    with pytest.raises(IllegalAction):
        buy(stage(Creature.SATYR, gold=10), SatyrEffect(FOE))  # rien à voler


def test_satyr_fourth_philosopher_makes_a_metropolis() -> None:
    state = set_player(stage(Creature.SATYR, gold=10), FOE, philosophers=1)
    state = set_player(state, ME, philosophers=3)
    with pytest.raises(IllegalAction):
        buy(state, SatyrEffect(FOE))
    out, _ = buy(state, SatyrEffect(FOE, metropolis_island=1))
    assert out.buildings[1][0] is Building.METROPOLIS and out.player(ME).philosophers == 0


def test_sylph_moves_fleets_up_to_ten_cells() -> None:
    state = stage(Creature.SYLPH, fleets={h(1): (ME, 1), h(6): (ME, 1)}, gold=10)
    moves = (MoveFleets(ME, h(1), 1, go(2, 3, 4)), MoveFleets(ME, h(6), 1, go(5)))
    out, _ = buy(state, SylphEffect(moves))
    assert out.fleets == {h(4): (ME, 1), h(5): (ME, 1)}
    too_long = tuple(MoveFleets(ME, h(1), 1, (FleetStep(h(2)),)) for _ in range(11))
    with pytest.raises(IllegalAction):
        buy(state, SylphEffect(too_long))


def test_chimera_copies_a_discarded_creature_and_reshuffles() -> None:
    state = stage(Creature.CHIMERA, gold=10, troops={2: (FOE, 1)})
    state = replace(state, creature_discard=(Creature.HARPY,), creature_draw=(Creature.GIANT,))
    out, _ = buy(state, ChimeraEffect(Creature.HARPY, HarpyEffect(2)))
    assert out.troops == {}
    assert out.creature_discard == ()
    assert sorted(out.creature_draw) == sorted([Creature.GIANT, Creature.HARPY, Creature.CHIMERA])
    with pytest.raises(IllegalAction):  # carte absente de la défausse
        buy(state, ChimeraEffect(Creature.GIANT, GiantEffect(2, 0)))


def test_pegasus_into_enemy_troops_starts_a_battle() -> None:
    state = stage(
        Creature.PEGASUS,
        fleets=CHAIN,
        troops={1: (ME, 3), 2: (FOE, 2)},
        owners={1: ME, 2: FOE, 3: FOE},
        gold=10,
    )
    out, _ = apply(state, BuyCreature(ME, 0, PegasusEffect(1, 2, 3)), Dice(0, 3))
    assert out.battle is not None
