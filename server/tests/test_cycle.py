import random
from dataclasses import replace

from iraklia.board import load_map
from iraklia.cards import ALL_CREATURES, MAIN_GODS, Creature, God
from iraklia.cycle import arrange_gods, income, refresh_creatures
from iraklia.engine import new_game
from iraklia.hexgrid import Hex
from iraklia.state import GameState

from .boards import make_board


def bare_state(players: int = 5, cycle: int = 1) -> GameState:
    """État vide (aucune île) pour tester les briques une à une."""
    board = make_board([(0, 0), (1, 0)], {}, players=players)
    state, _ = new_game(board, random.Random(0))
    return replace(
        state,
        cycle=cycle,
        creature_track=(None, None, None),
        creature_draw=ALL_CREATURES,
        creature_discard=(),
    )


# --- revenus ------------------------------------------------------------------------------


def test_every_player_starts_with_2_gold_of_income_on_the_five_player_map() -> None:
    state, _ = new_game(load_map(5), random.Random(1))
    assert [income(state, p) for p in range(1, 6)] == [2, 2, 2, 2, 2]


def test_income_counts_islands_prosperity_and_sea_commerce() -> None:
    board = make_board([(0, 0), (1, 0), (2, 0)], {1: [(5, 5)], 2: [(6, 6)]}, [(1, 2, 0)], players=3)
    state, _ = new_game(board, random.Random(0))
    sea_commerce = replace(board, horns_at_sea=frozenset({Hex(2, 0)}))
    state = replace(
        state,
        board=sea_commerce,
        island_owner={1: 1, 2: 2},
        extra_prosperity={1: 2},
        fleets={Hex(2, 0): (1, 1)},
    )
    assert income(state, 1) == 0 + 2 + 1  # île 1 (0 corne + 2 marqueurs) + case de commerce
    assert income(state, 2) == 0
    assert income(state, 3) == 0


# --- piste des créatures ------------------------------------------------------------------


def test_track_grows_over_the_first_three_cycles() -> None:
    state = bare_state(cycle=1)
    state = refresh_creatures(state, random.Random(0))
    assert [c is not None for c in state.creature_track] == [True, False, False]

    first = state.creature_track[0]
    state = refresh_creatures(replace(state, cycle=2), random.Random(0))
    # la carte non utilisée glisse d'une case, une nouvelle prend la case à 4 PO
    assert state.creature_track[1] == first
    assert state.creature_track[0] not in (None, first)
    assert state.creature_track[2] is None

    state = refresh_creatures(replace(state, cycle=3), random.Random(0))
    assert all(c is not None for c in state.creature_track)


def test_second_cycle_after_the_first_creature_was_used() -> None:
    state = refresh_creatures(bare_state(cycle=1), random.Random(0))
    used = replace(state, cycle=2, creature_track=(None, None, None))
    state = refresh_creatures(used, random.Random(0))
    assert state.creature_track[0] is not None and state.creature_track[1] is not None
    assert state.creature_track[2] is None


def test_unused_cheapest_creature_is_discarded_and_others_slide() -> None:
    a, b, c = Creature.SIREN, Creature.PEGASUS, Creature.GIANT
    state = replace(bare_state(cycle=5), creature_track=(a, b, c), creature_draw=(Creature.SPHINX,))
    state = refresh_creatures(state, random.Random(0))
    assert state.creature_discard == (c,)
    assert state.creature_track == (Creature.SPHINX, a, b)


def test_rulebook_example_gap_and_slide() -> None:
    # Cycle précédent : la créature à 3 PO a été prise ; Minotaure (2 PO) défaussé, Pégase glisse.
    state = replace(
        bare_state(cycle=5),
        creature_track=(Creature.PEGASUS, None, Creature.MINOTAUR),
        creature_draw=(Creature.KRAKEN, Creature.DRYAD),
    )
    state = refresh_creatures(state, random.Random(0))
    assert state.creature_track == (Creature.KRAKEN, Creature.DRYAD, Creature.PEGASUS)
    assert state.creature_discard == (Creature.MINOTAUR,)


def test_empty_draw_pile_reshuffles_the_discard() -> None:
    state = replace(
        bare_state(cycle=5),
        creature_track=(None, None, Creature.CHIRON),
        creature_draw=(),
        creature_discard=(Creature.SATYR, Creature.HARPY),
    )
    state = refresh_creatures(state, random.Random(0))
    cards = [*state.creature_track, *state.creature_draw, *state.creature_discard]
    assert sorted(c for c in cards if c) == sorted(
        [Creature.CHIRON, Creature.SATYR, Creature.HARPY]
    )
    assert all(c is not None for c in state.creature_track)


# --- ordre des dieux ----------------------------------------------------------------------


def test_five_players_all_four_gods_visible() -> None:
    visible, hidden = arrange_gods(1, 5, (), (), random.Random(3))
    assert sorted(visible) == sorted(MAIN_GODS) and hidden == ()


def test_four_players_hidden_god_opens_next_cycle() -> None:
    visible, hidden = arrange_gods(1, 4, (), (), random.Random(3))
    assert len(visible) == 3 and len(hidden) == 1
    nxt_visible, nxt_hidden = arrange_gods(2, 4, visible, hidden, random.Random(4))
    assert nxt_visible[0] == hidden[0]
    assert sorted((*nxt_visible, *nxt_hidden)) == sorted(MAIN_GODS)
    assert len(nxt_visible) == 3 and len(nxt_hidden) == 1


def test_three_players_pairs_alternate_then_reshuffle() -> None:
    visible, hidden = arrange_gods(1, 3, (), (), random.Random(3))
    assert len(visible) == 2 and len(hidden) == 2
    second_visible, second_hidden = arrange_gods(2, 3, visible, hidden, random.Random(9))
    assert second_visible == hidden and second_hidden == visible
    third_visible, third_hidden = arrange_gods(
        3, 3, second_visible, second_hidden, random.Random(5)
    )
    assert sorted((*third_visible, *third_hidden)) == sorted(MAIN_GODS)


def test_two_players_use_the_four_player_rotation() -> None:
    visible, hidden = arrange_gods(1, 2, (), (), random.Random(0))
    assert len(visible) == 3 and len(hidden) == 1
    next_visible, next_hidden = arrange_gods(2, 2, visible, hidden, random.Random(1))
    assert next_visible[0] == hidden[0]  # le dieu caché ouvre le cycle suivant
    assert sorted((*next_visible, *next_hidden)) == sorted(MAIN_GODS)
    assert God.APOLLO not in MAIN_GODS
