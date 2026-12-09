import random
from dataclasses import replace

import pytest

from iraklia.cards import Creature, God
from iraklia.combat import valid_retreats
from iraklia.creatures import (
    BuyCreature,
    ChimeraEffect,
    GiantEffect,
    HarpyEffect,
    PegasusEffect,
)
from iraklia.engine import EndTurn, IllegalAction, apply
from iraklia.figurines import FigurineEffect, KrakenEffect, PolyphemusEffect
from iraklia.movement import FleetStep, MoveFleets, MoveTroops
from iraklia.state import Battle, Figurine, GameState

from .dice import Dice
from .test_creatures import stage
from .test_movement import CHAIN, FOE, ME, h

RNG = random.Random(3)


def play(state: GameState, effect, rng: random.Random = RNG):  # type: ignore[no-untyped-def]
    return apply(state, BuyCreature(ME, 0, effect), rng)


def with_fig(state: GameState, creature: Creature, player: int, island: int) -> GameState:
    return replace(state, figurines=(*state.figurines, Figurine(creature, player, island)))


# --- cycle de vie ---------------------------------------------------------------------------


def test_island_figurine_is_placed_and_its_card_stays_in_play() -> None:
    state = stage(Creature.MEDUSA, gold=10)
    out, _ = play(state, FigurineEffect(Creature.MEDUSA, 2))
    assert out.figurines == (Figurine(Creature.MEDUSA, ME, 2),)
    assert out.creature_discard == ()


def test_figurines_leave_at_the_start_of_the_owners_next_turn() -> None:
    state = with_fig(stage(Creature.FATES, gold=10), Creature.CHIRON, 3, 2)
    out, _ = apply(state, EndTurn(ME), RNG)  # c'est maintenant au joueur 3 : sa figurine part
    assert out.figurines == () and out.creature_discard == (Creature.CHIRON,)
    other = with_fig(stage(Creature.FATES, gold=10), Creature.CHIRON, ME, 2)
    out, _ = apply(other, EndTurn(ME), RNG)  # celle du joueur qui vient de jouer reste
    assert len(out.figurines) == 1


def test_two_figurines_on_one_island_cancel_each_other() -> None:
    state = with_fig(stage(Creature.MEDUSA, gold=10), Creature.CHIRON, FOE, 2)
    out, _ = play(state, FigurineEffect(Creature.MEDUSA, 2))
    assert out.figurines == ()
    assert sorted(out.creature_discard) == sorted([Creature.CHIRON, Creature.MEDUSA])


def test_wrong_creature_in_figurine_params() -> None:
    with pytest.raises(IllegalAction):
        play(stage(Creature.MEDUSA, gold=10), FigurineEffect(Creature.CHIRON, 2))
    with pytest.raises(IllegalAction):
        play(stage(Creature.MEDUSA, gold=10), FigurineEffect(Creature.MEDUSA, 9))


# --- Minotaure ------------------------------------------------------------------------------


def minotaur_defense() -> GameState:
    state = stage(
        Creature.FATES,
        fleets=CHAIN,
        troops={1: (ME, 3)},
        owners={1: ME, 2: FOE, 3: FOE},
        god=God.ARES,
    )
    return with_fig(state, Creature.MINOTAUR, FOE, 2)


def test_a_lone_minotaur_defends_the_island() -> None:
    state, _ = apply(minotaur_defense(), MoveTroops(ME, 1, 2, 3), Dice(0, 3))
    assert state.battle is not None  # pas de prise sans combat
    assert state.battle.defender == FOE


def test_minotaur_counts_as_two_troops_and_dies_last() -> None:
    state, _ = apply(minotaur_defense(), MoveTroops(ME, 1, 2, 3), Dice(3, 0))  # 3+3 contre 0+2
    assert state.battle is None and state.island_owner[2] == ME
    assert state.figurines == () and Creature.MINOTAUR in state.creature_discard


def test_troops_fall_before_the_minotaur() -> None:
    base = minotaur_defense()
    base = replace(base, troops={**base.troops, 2: (FOE, 1)})
    state, _ = apply(
        base, MoveTroops(ME, 1, 2, 3), Dice(2, 0)
    )  # 5 contre 3 : le défenseur perd 1 troupe
    assert state.battle is not None
    assert 2 not in state.troops and len(state.figurines) == 1  # la troupe tombe, pas le Minotaure


def test_minotaur_never_retreats() -> None:
    state, _ = apply(minotaur_defense(), MoveTroops(ME, 1, 2, 3), Dice(0, 3))
    battle = state.battle
    assert battle is not None
    assert valid_retreats(state, battle, FOE) == []


# --- Méduse, Chiron ------------------------------------------------------------------------------


def test_medusa_freezes_the_troops_of_the_island() -> None:
    state = stage(Creature.FATES, fleets=CHAIN, troops={1: (ME, 2)}, god=God.ARES)
    state = with_fig(state, Creature.MEDUSA, FOE, 1)
    with pytest.raises(IllegalAction):
        apply(state, MoveTroops(ME, 1, 2, 1), RNG)
    free = replace(state, figurines=())
    apply(free, MoveTroops(ME, 1, 2, 1), RNG)  # sans Méduse : aucun obstacle
    # on peut toujours y débarquer
    landing = stage(Creature.FATES, fleets=CHAIN, troops={2: (ME, 2)}, god=God.ARES)
    landing = with_fig(landing, Creature.MEDUSA, FOE, 1)
    out, _ = apply(landing, MoveTroops(ME, 2, 1, 1), RNG)
    assert out.troops[1] == (ME, 1) or out.battle is None


def test_medusa_blocks_the_defenders_retreat() -> None:
    state = stage(
        Creature.FATES,
        fleets=CHAIN | {h(7, 1): (FOE, 1)},
        troops={1: (ME, 3), 2: (FOE, 2)},
        owners={1: ME, 2: FOE, 3: FOE},
        god=God.ARES,
    )
    state = with_fig(state, Creature.MEDUSA, ME, 2)
    battle = Battle("land", 2, ME, 2, FOE)
    assert valid_retreats(state, battle, FOE) == []


def test_chiron_protects_against_pegasus_giant_and_harpy() -> None:
    chiron = with_fig(
        stage(Creature.PEGASUS, troops={1: (ME, 2), 2: (FOE, 1)}, gold=10),
        Creature.CHIRON,
        FOE,
        2,
    )
    with pytest.raises(IllegalAction):
        play(chiron, PegasusEffect(1, 2, 1))
    giant = replace(chiron, creature_track=(Creature.GIANT, None, None))
    with pytest.raises(IllegalAction):
        play(giant, GiantEffect(2, 0))
    harpy = replace(chiron, creature_track=(Creature.HARPY, None, None))
    with pytest.raises(IllegalAction):
        play(harpy, HarpyEffect(2))


# --- Polyphème, Kraken ---------------------------------------------------------------------


def polyphemus_state() -> GameState:
    state = stage(
        Creature.POLYPHEMUS,
        fleets={h(3): (FOE, 1), h(4, 1): (ME, 1)},
        owners={1: ME, 2: 0, 3: FOE},
        gold=10,
    )
    return state


def test_polyphemus_pushes_fleets_and_destroys_the_one_without_room() -> None:
    effect = PolyphemusEffect(3, pushes=((h(3), h(4)), (h(4, 1), None)))
    out, _ = play(polyphemus_state(), effect)
    assert out.fleets == {h(4): (FOE, 1)}  # la flotte de ME n'avait nulle part où aller
    assert out.figurines == (Figurine(Creature.POLYPHEMUS, ME, 3),)


def test_polyphemus_rules_on_pushes() -> None:
    state = polyphemus_state()
    with pytest.raises(IllegalAction):  # case occupée oubliée
        play(state, PolyphemusEffect(3, pushes=((h(3), h(4)),)))
    with pytest.raises(IllegalAction):  # destruction alors qu'un déplacement existe
        play(state, PolyphemusEffect(3, pushes=((h(3), None), (h(4, 1), h(4)))))
    with pytest.raises(IllegalAction):  # destination sur le rivage
        play(state, PolyphemusEffect(3, pushes=((h(3), h(2)), (h(4, 1), h(4)))))
    with pytest.raises(IllegalAction):  # deux couleurs sur la même case
        play(state, PolyphemusEffect(3, pushes=((h(3), h(4)), (h(4, 1), h(4)))))


def test_nobody_can_land_fleets_next_to_polyphemus() -> None:
    base = stage(Creature.FATES, god=God.POSEIDON, fleets={h(1): (ME, 1), h(5): (ME, 1)})
    state = with_fig(base, Creature.POLYPHEMUS, FOE, 3)
    with pytest.raises(IllegalAction):  # (2,0) est sur le rivage de l'île 3
        apply(state, MoveFleets(ME, h(1), 1, (FleetStep(h(2)),)), RNG)
    out, _ = apply(state, MoveFleets(ME, h(5), 1, (FleetStep(h(6)),)), RNG)
    assert h(6) in out.fleets


def test_kraken_destroys_fleets_and_forbids_its_cell() -> None:
    state = stage(Creature.KRAKEN, fleets={h(3): (FOE, 1), h(4): (ME, 2), h(6): (FOE, 1)}, gold=10)
    out, _ = play(state, KrakenEffect(h(3), (h(4),)))
    assert out.fleets == {h(6): (FOE, 1)}
    assert out.kraken == h(4)
    assert out.player(ME).gold == 10 - 4 - 1  # 1 PO par case d'avance
    assert out.creature_discard == (Creature.KRAKEN,)  # carte défaussée aussitôt
    with pytest.raises(IllegalAction):
        play(state, KrakenEffect(h(3), (h(5),)))  # pas voisine
    seaman = replace(out, action_order=((ME, God.POSEIDON),), fleets={h(5): (ME, 1)})
    with pytest.raises(IllegalAction):
        apply(seaman, MoveFleets(ME, h(5), 1, (FleetStep(h(4)),)), RNG)


def test_kraken_cannot_be_afforded_beyond_the_gold() -> None:
    with pytest.raises(IllegalAction):
        play(stage(Creature.KRAKEN, gold=5), KrakenEffect(h(3), (h(4), h(5))))


def test_chimera_can_copy_a_figurine_creature_without_duplicating_cards() -> None:
    state = stage(Creature.CHIMERA, gold=10)
    state = replace(state, creature_discard=(Creature.CHIRON,), creature_draw=(Creature.GIANT,))
    out, _ = play(state, ChimeraEffect(Creature.CHIRON, FigurineEffect(Creature.CHIRON, 2)))
    assert out.figurines == (Figurine(Creature.CHIRON, ME, 2),)
    assert sorted(out.creature_draw) == sorted([Creature.GIANT, Creature.CHIMERA])
