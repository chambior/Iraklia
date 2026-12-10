import random
from dataclasses import replace

import pytest

from iraklia.board import load_map
from iraklia.cards import God
from iraklia.engine import (
    EndTurn,
    IllegalAction,
    PlaceBid,
    apply,
    metropolis_count,
    new_game,
    offering_cost,
    offerings_cost,
)
from iraklia.events import (
    ActionsStarted,
    ApolloIncome,
    BidDisplaced,
    Event,
    GameWon,
    OfferingsPaid,
)
from iraklia.slots import with_metropolis
from iraklia.state import GameState, Phase, PlayerState


def start(seed: int = 7) -> tuple[GameState, random.Random]:
    rng = random.Random(seed)
    state, _ = new_game(load_map(5), rng)
    return state, rng


def gods(state: GameState) -> list[God]:
    return list(state.gods_visible)


def bid(state: GameState, rng: random.Random, god: God, amount: int = 0) -> GameState:
    """Fait miser le joueur dont c'est le tour (ou le joueur délogé)."""
    player = state.displaced[0] if state.displaced else state.turn_order[state.bid_cursor]
    return apply(state, PlaceBid(player, god, amount), rng)[0]


def all_bid_apollo(state: GameState, rng: random.Random) -> GameState:
    for _ in range(state.player_count):
        state = bid(state, rng, God.APOLLO)
    return state


# --- démarrage ----------------------------------------------------------------------------


def test_new_game() -> None:
    state, _ = start()
    assert state.cycle == 1 and state.phase is Phase.OFFERINGS
    assert sorted(state.turn_order) == [1, 2, 3, 4, 5]
    assert [p.gold for p in state.players] == [7] * 5  # 5 PO + 2 PO de revenu du premier cycle
    assert sorted(gods(state)) == sorted([God.POSEIDON, God.ARES, God.ZEUS, God.ATHENA])
    assert sum(1 for c in state.creature_track if c) == 1
    assert len(state.creature_draw) == 16


def test_new_game_is_deterministic() -> None:
    a, _ = new_game(load_map(5), random.Random(42))
    b, _ = new_game(load_map(5), random.Random(42))
    assert a == b


def test_starting_islands_belong_to_their_players() -> None:
    state, _ = start()
    owned = [o for o in state.island_owner.values() if o]
    assert sorted(owned) == [1, 1, 2, 2, 3, 3, 4, 4, 5, 5]
    assert len(state.troops) == 10


# --- offrandes ----------------------------------------------------------------------------


def test_only_the_player_to_move_can_bid() -> None:
    state, rng = start()
    wrong = next(p for p in range(1, 6) if p != state.turn_order[0])
    with pytest.raises(IllegalAction):
        apply(state, PlaceBid(wrong, gods(state)[0], 1), rng)


def test_bid_rules() -> None:
    state, rng = start()
    first, second = state.turn_order[:2]
    god = gods(state)[0]
    with pytest.raises(IllegalAction):  # offrande nulle
        apply(state, PlaceBid(first, god, 0), rng)
    with pytest.raises(IllegalAction):  # plus que ce qu'on peut payer (7 PO)
        apply(state, PlaceBid(first, god, 8), rng)
    with pytest.raises(IllegalAction):  # Apollon est gratuit : pas de mise
        apply(state, PlaceBid(first, God.APOLLO, 3), rng)
    state = bid(state, rng, god, 3)
    with pytest.raises(IllegalAction):  # il faut surenchérir
        apply(state, PlaceBid(second, god, 3), rng)
    state = apply(state, PlaceBid(second, god, 4), rng)[0]
    assert state.bids[god].player == second and state.bids[god].amount == 4


def test_bid_is_capped_at_20_like_the_physical_track() -> None:
    state, rng = start()
    first = state.turn_order[0]
    god = gods(state)[0]
    rich = replace(
        state,
        players=tuple(replace(p, gold=40) if p.id == first else p for p in state.players),
    )
    with pytest.raises(IllegalAction):
        apply(rich, PlaceBid(first, god, 21), rng)
    assert apply(rich, PlaceBid(first, god, 20), rng)[0].bids[god].amount == 20


def test_unknown_or_hidden_god() -> None:
    state, rng = start()
    state = replace(state, gods_visible=state.gods_visible[:2])
    hidden = next(
        g for g in (God.POSEIDON, God.ARES, God.ZEUS, God.ATHENA) if g not in state.gods_visible
    )
    with pytest.raises(IllegalAction):
        apply(state, PlaceBid(state.turn_order[0], hidden, 1), rng)


def test_displaced_player_must_rebid_immediately_on_another_god() -> None:
    state, rng = start()
    a, b, c = state.turn_order[:3]
    g1, g2 = gods(state)[:2]
    state = bid(state, rng, g1, 5)  # a
    state, events = apply(state, PlaceBid(b, g1, 6), rng)  # b déloge a
    assert BidDisplaced(a, g1) in events
    assert state.displaced == (a, g1, 5)
    with pytest.raises(IllegalAction):  # c ne peut pas passer devant le joueur délogé
        apply(state, PlaceBid(c, g2, 1), rng)
    with pytest.raises(IllegalAction):  # a ne peut pas rester sur le même dieu
        apply(state, PlaceBid(a, g1, 9), rng)
    state = apply(state, PlaceBid(a, g2, 1), rng)[0]
    assert state.displaced is None and state.bid_cursor == 2  # a ne consomme pas de tour


def test_chain_of_displacements() -> None:
    state, rng = start()
    a, b, c = state.turn_order[:3]
    g1, g2 = gods(state)[:2]
    state = bid(state, rng, g1, 5)  # a sur g1
    state = bid(state, rng, g1, 6)  # b déloge a
    state = apply(state, PlaceBid(a, g2, 1), rng)[0]  # a sur g2
    state, events = apply(state, PlaceBid(c, g2, 3), rng)  # c déloge a
    assert BidDisplaced(a, g2) in events
    state, events = apply(state, PlaceBid(a, g1, 7), rng)  # a revient sur g1 et déloge b
    assert BidDisplaced(b, g1) in events and state.displaced == (b, g1, 6)


def test_apollo_is_free_and_shared() -> None:
    state, rng = start()
    state = bid(state, rng, God.APOLLO)
    state = bid(state, rng, God.APOLLO)
    assert state.apollo_order == tuple(state.turn_order[:2])
    assert state.bids == {}


def test_displaced_player_can_always_fall_back_on_apollo() -> None:
    state, rng = start()
    a, b = state.turn_order[:2]
    g = gods(state)[0]
    state = bid(state, rng, g, 2)
    state = bid(state, rng, g, 3)
    state = apply(state, PlaceBid(a, God.APOLLO), rng)[0]
    assert state.displaced is None and state.apollo_order == (a,)


def test_offering_cost_with_priests() -> None:
    state, _ = start()
    p = state.player(1)
    assert offering_cost(p, 5) == 5
    assert offering_cost(replace(p, priests=2), 5) == 3
    assert offering_cost(replace(p, priests=9), 5) == 1  # jamais moins de 1 PO


def test_priests_make_a_bid_affordable_and_cheaper() -> None:
    state, rng = start()
    first = state.turn_order[0]
    players = list(state.players)
    players[first - 1] = replace(players[first - 1], gold=7, priests=2)
    state = replace(state, players=tuple(players))
    god = gods(state)[0]
    state = apply(state, PlaceBid(first, god, 9), rng)[0]  # 9 - 2 Prêtres = 7 = tout son or
    assert state.bids[god].amount == 9
    with pytest.raises(IllegalAction):  # sans Prêtres, la même offrande est impayable
        apply(
            replace(state, bids={}, bid_cursor=0, players=new_players_no_priests(state)),
            PlaceBid(first, god, 9),
            rng,
        )


def new_players_no_priests(state: GameState) -> tuple[PlayerState, ...]:
    return tuple(replace(p, priests=0) for p in state.players)


def test_closing_the_offerings_pays_and_orders_the_actions() -> None:
    state, rng = start()
    order = state.turn_order
    g = gods(state)
    events: list[Event] = []
    amounts = [2, 3, 4]
    for i, player in enumerate(order[:3]):
        state, events = apply(state, PlaceBid(player, g[i], amounts[i]), rng)
    state, events = apply(state, PlaceBid(order[3], God.APOLLO), rng)
    assert state.phase is Phase.OFFERINGS
    state, events = apply(state, PlaceBid(order[4], God.APOLLO), rng)

    assert state.phase is Phase.ACTIONS
    paid = next(e for e in events if isinstance(e, OfferingsPaid))
    assert dict(paid.payments) == {order[0]: 2, order[1]: 3, order[2]: 4}
    assert [state.player(p).gold for p in order] == [5, 4, 3, 7, 7]
    assert state.action_order == (
        (order[0], g[0]),
        (order[1], g[1]),
        (order[2], g[2]),
        (order[3], God.APOLLO),
        (order[4], God.APOLLO),
    )
    assert any(isinstance(e, ActionsStarted) for e in events)


def test_a_god_without_bidder_is_skipped() -> None:
    state, rng = start()
    state = all_bid_apollo(state, rng)
    assert state.phase is Phase.ACTIONS
    assert [god for _, god in state.action_order] == [God.APOLLO] * 5


def test_no_bidding_outside_the_offering_phase() -> None:
    state, rng = start()
    state = all_bid_apollo(state, rng)
    with pytest.raises(IllegalAction):
        apply(state, PlaceBid(state.turn_order[0], God.APOLLO), rng)


# --- actions, Apollon, fin de cycle -------------------------------------------------------


def test_only_the_player_to_act_can_end_turn() -> None:
    state, rng = start()
    state = all_bid_apollo(state, rng)
    current = state.action_order[0][0]
    other = next(p for p in range(1, 6) if p != current)
    with pytest.raises(IllegalAction):
        apply(state, EndTurn(other), rng)


def island_of(state: GameState, player: int) -> int:
    return next(i for i, owner in state.island_owner.items() if owner == player)


def test_apollo_pays_1_gold_with_several_islands_and_blesses_one_island() -> None:
    state, rng = start()
    state = all_bid_apollo(state, rng)
    first = state.action_order[0][0]
    gold = state.player(first).gold
    with pytest.raises(IllegalAction):  # le premier joueur d'Apollon doit choisir une île
        apply(state, EndTurn(first), rng)
    with pytest.raises(IllegalAction):  # et une île à lui
        other_island = next(i for i, o in state.island_owner.items() if o and o != first)
        apply(state, EndTurn(first, other_island), rng)
    island = island_of(state, first)
    state, events = apply(state, EndTurn(first, island), rng)
    assert state.player(first).gold == gold + 1
    assert state.extra_prosperity == {island: 1}
    assert ApolloIncome(first, 1, island) in events


def test_second_apollo_player_gets_income_but_no_marker() -> None:
    state, rng = start()
    state = all_bid_apollo(state, rng)
    first, second = state.action_order[0][0], state.action_order[1][0]
    state = apply(state, EndTurn(first, island_of(state, first)), rng)[0]
    with pytest.raises(IllegalAction):
        apply(state, EndTurn(second, island_of(state, second)), rng)
    gold = state.player(second).gold
    state = apply(state, EndTurn(second), rng)[0]
    assert state.player(second).gold == gold + 1
    assert state.extra_prosperity == {island_of(state, first): 1}


def test_apollo_pays_4_gold_with_a_single_island() -> None:
    state, rng = start()
    state = all_bid_apollo(state, rng)
    first = state.action_order[0][0]
    keep = island_of(state, first)
    owners = {i: (o if o != first or i == keep else 0) for i, o in state.island_owner.items()}
    state = replace(state, island_owner=owners)
    gold = state.player(first).gold
    state = apply(state, EndTurn(first, keep), rng)[0]
    assert state.player(first).gold == gold + 4


def play_cycle(state: GameState, rng: random.Random) -> GameState:
    """Fait jouer un cycle où tout le monde prend Apollon puis termine son tour."""
    state = all_bid_apollo(state, rng)
    for index, (player, _) in enumerate(state.action_order):
        island = island_of(state, player) if index == 0 else None
        state = apply(state, EndTurn(player, island), rng)[0]
    return state


def test_next_cycle_starts_with_the_last_player_to_act() -> None:
    state, rng = start()
    state = all_bid_apollo(state, rng)
    acted = [player for player, _ in state.action_order]
    for index, player in enumerate(acted):
        island = island_of(state, player) if index == 0 else None
        state, events = apply(state, EndTurn(player, island), rng)
    assert state.cycle == 2 and state.phase is Phase.OFFERINGS
    assert state.turn_order == tuple(reversed(acted))
    assert state.bids == {} and state.apollo_order == ()
    assert sum(1 for c in state.creature_track if c) == 2


def test_gold_accumulates_over_cycles() -> None:
    state, rng = start()
    before = [p.gold for p in state.players]
    state = play_cycle(state, rng)
    # Apollon (+1 PO, une île au moins) puis le revenu du cycle 2 (2 PO, +1 pour l'île bénie)
    assert sum(p.gold for p in state.players) - sum(before) == 5 * 1 + 5 * 2 + 1


# --- victoire -----------------------------------------------------------------------------


def with_metropolises(state: GameState, counts: dict[int, int]) -> GameState:
    buildings = dict(state.buildings)
    for player, count in counts.items():
        islands = [i for i, o in state.island_owner.items() if o == player][:count]
        for island in islands:
            buildings[island] = with_metropolis(buildings[island])
    return replace(state, buildings=buildings)


def test_game_continues_with_a_single_metropolis() -> None:
    state, rng = start()
    state = with_metropolises(state, {1: 1})
    assert metropolis_count(state, 1) == 1
    assert play_cycle(state, rng).phase is Phase.OFFERINGS


def test_two_metropolises_win_at_the_end_of_the_cycle() -> None:
    state, rng = start()
    state = with_metropolises(state, {3: 2})
    state = all_bid_apollo(state, rng)
    events: list[Event] = []
    for index, (player, _) in enumerate(state.action_order):
        island = island_of(state, player) if index == 0 else None
        state, events = apply(state, EndTurn(player, island), rng)
        if index < len(state.action_order) - 1:
            assert state.phase is Phase.ACTIONS  # jamais de victoire en milieu de cycle
    assert state.phase is Phase.FINISHED and state.winners == (3,)
    assert GameWon((3,)) in events
    with pytest.raises(IllegalAction):
        apply(state, PlaceBid(1, God.APOLLO), rng)


def test_richest_wins_when_several_players_have_two_metropolises() -> None:
    state, rng = start()
    state = with_metropolises(state, {2: 2, 4: 2})
    players = list(state.players)
    players[3] = replace(players[3], gold=50)
    state = replace(state, players=tuple(players))
    state = play_cycle(state, rng)
    assert state.phase is Phase.FINISHED and state.winners == (4,)


# --- 2 joueurs (livret p. 6) ----------------------------------------------------------------


def start_two(seed: int = 3) -> tuple[GameState, random.Random]:
    rng = random.Random(seed)
    state, _ = new_game(load_map(2), rng)
    return state, rng


def test_two_player_game_gives_each_player_two_offering_pawns() -> None:
    state, _ = start_two()
    assert sorted(state.turn_order) == [1, 1, 2, 2]
    assert len(gods(state)) == 3  # comme à 4 joueurs : un dieu face cachée


def test_two_player_offerings_are_paid_together_with_one_priest_discount() -> None:
    player = PlayerState(1, 20, priests=1)
    assert offerings_cost(player, [3, 4]) == 6  # 7 PO − 1 pour la totalité
    assert offerings_cost(replace(player, priests=9), [3, 4]) == 2  # au moins 1 PO par offrande
    assert offerings_cost(player, []) == 0
    assert offerings_cost(player, [5]) == offering_cost(player, 5)


def test_two_player_bids_must_all_be_payable_and_can_knock_oneself() -> None:
    state, rng = start_two()
    state = replace(state, players=tuple(replace(p, gold=6) for p in state.players))
    first = state.turn_order[state.bid_cursor]
    zeus, athena, *_ = gods(state)
    state = apply(state, PlaceBid(first, zeus, 4), rng)[0]
    # un joueur ne peut pas promettre plus que ce qu'il possède au total
    while state.turn_order[state.bid_cursor] != first:
        state = apply(state, PlaceBid(state.turn_order[state.bid_cursor], God.APOLLO, 0), rng)[0]
    with pytest.raises(IllegalAction):
        apply(state, PlaceBid(first, athena, 3), rng)  # 4 + 3 > 6
    state, events = apply(state, PlaceBid(first, zeus, 5), rng)  # surenchère sur son propre pion
    assert any(isinstance(e, BidDisplaced) and e.player == first for e in events)
    assert state.displaced is not None and state.displaced[0] == first


def test_two_player_game_runs_and_pays_each_player_once() -> None:
    state, rng = start_two()
    zeus, athena, *_ = gods(state)
    gold = {p.id: p.gold for p in state.players}
    for god, amount in ((zeus, 2), (athena, 3)):
        player = state.turn_order[state.bid_cursor]
        state = apply(state, PlaceBid(player, god, amount), rng)[0]
    while state.phase is Phase.OFFERINGS:
        player = state.displaced[0] if state.displaced else state.turn_order[state.bid_cursor]
        state = apply(state, PlaceBid(player, God.APOLLO, 0), rng)[0]
    assert len(state.action_order) == 4
    spent = {pid: gold[pid] - state.player(pid).gold for pid in gold}
    assert sum(spent.values()) == 5  # 2 + 3 PO, quels que soient les joueurs


def test_two_player_game_ends_with_three_metropolises() -> None:
    state, rng = start_two()
    islands = [i for i, o in state.island_owner.items() if o == 1][:2]
    neutral = next(i for i, o in state.island_owner.items() if o == 0)
    buildings = dict(state.buildings)
    for island in (*islands, neutral):
        buildings[island] = with_metropolis(buildings[island])
    two = replace(state, buildings=buildings, island_owner={**state.island_owner, neutral: 1})
    assert metropolis_count(two, 1) == 3
    finished = replace(two, phase=Phase.ACTIONS, action_order=((1, God.APOLLO),), action_cursor=0)
    ended, events = apply(finished, EndTurn(1, apollo_island=islands[0]), rng)
    assert ended.phase is Phase.FINISHED and any(isinstance(e, GameWon) for e in events)


def test_two_apollo_pawns_of_one_player_give_income_twice_but_one_marker() -> None:
    state, rng = start_two()
    owned = [i for i, o in state.island_owner.items() if o == 1]
    state = replace(
        state,
        phase=Phase.ACTIONS,
        action_order=((1, God.APOLLO), (1, God.APOLLO)),
        apollo_order=(1, 1),
        action_cursor=0,
    )
    state, _ = apply(state, EndTurn(1, apollo_island=owned[0]), rng)
    assert state.extra_prosperity == {owned[0]: 1}
    with pytest.raises(IllegalAction):
        apply(state, EndTurn(1, apollo_island=owned[0]), rng)  # pas de 2e marqueur
    before = state.player(1).gold
    state, events = apply(state, EndTurn(1), rng)
    assert any(isinstance(e, ApolloIncome) and e.player == 1 for e in events)
    assert state.extra_prosperity == {owned[0]: 1}
    assert state.cycle == 2 and state.player(1).gold > before  # revenu d'Apollon + revenu du cycle
