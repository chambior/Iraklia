"""Parties complètes jouées par des robots simples sur la carte à 5 joueurs : on vérifie que le
moteur ne plante pas et que les invariants tiennent à chaque action."""

import random
from collections.abc import Iterator

import pytest

from iraklia.board import load_map
from iraklia.cards import MAIN_GODS, God
from iraklia.combat import Retreat, Stand, valid_retreats
from iraklia.creatures import BuyCreature, FatesEffect
from iraklia.engine import (
    Action,
    Build,
    EndTurn,
    IllegalAction,
    MoveTroops,
    PlaceBid,
    RecruitFleets,
    RecruitPhilosophers,
    RecruitPriests,
    RecruitTroops,
    apply,
    new_game,
)
from iraklia.moves import MAX_FLEETS, MAX_TROOPS, fleets_in_play, troops_in_play
from iraklia.state import GameState, Phase


def check_invariants(state: GameState) -> None:
    for p in state.players:
        assert p.gold >= 0 and p.priests >= 0 and 0 <= p.philosophers < 4
        assert fleets_in_play(state, p.id) <= MAX_FLEETS
        assert troops_in_play(state, p.id) <= MAX_TROOPS
    for island, (owner, n) in state.troops.items():
        assert n >= 1 and island in state.board.islands
        assert state.island_owner.get(island) == owner or state.battle is not None
    for pos, (_, n) in state.fleets.items():
        assert n >= 1 and pos in state.board.sea
    for island, slots in state.buildings.items():
        assert len(slots) == state.board.islands[island].size
    cards = [*state.creature_draw, *state.creature_discard, *state.creature_track]
    cards += [f.creature for f in state.figurines]
    assert len([c for c in cards if c is not None]) == len(set(c for c in cards if c is not None))


def candidates(state: GameState, rng: random.Random) -> Iterator[Action]:
    if state.phase is Phase.OFFERINGS:
        bidder = state.displaced[0] if state.displaced else state.turn_order[state.bid_cursor]
        gods = [*state.gods_visible, God.APOLLO]
        rng.shuffle(gods)
        for god in gods:
            yield PlaceBid(bidder, god, rng.choice((0, 0, 1, 2)) if god is not God.APOLLO else 0)
        return
    if state.battle is not None:
        battle = state.battle
        who = battle.deciding
        assert who is not None
        options = valid_retreats(state, battle, who)
        if options and rng.random() < 0.5:
            yield Retreat(who, rng.choice(options))
        yield Stand(who)
        return
    player, god = state.action_order[state.action_cursor]
    mine = [i for i, o in state.island_owner.items() if o == player]
    for _ in range(3):
        if god is God.POSEIDON:
            seas = [c for c in state.board.sea if any(n in state.board.land for n in c.neighbors())]
            yield RecruitFleets(player, (rng.choice(seas),))
        elif god is God.ARES:
            yield RecruitTroops(player, (rng.choice(mine),))
            origins = [i for i, (o, _) in state.troops.items() if o == player]
            if origins:
                yield MoveTroops(
                    player, rng.choice(origins), rng.choice(list(state.board.islands)), 1
                )
        elif god is God.ZEUS:
            yield RecruitPriests(player)
        elif god is God.ATHENA:
            yield RecruitPhilosophers(player)
        if god in MAIN_GODS:
            island = rng.choice(mine) if mine else 0
            yield Build(player, island, 0)
            yield BuyCreature(player, rng.randrange(3), FatesEffect())
    first_apollo = god is God.APOLLO and state.apollo_order[0] == player and bool(mine)
    yield EndTurn(player, rng.choice(mine) if first_apollo else None)


def play(seed: int, max_steps: int = 4000) -> GameState:
    rng = random.Random(seed)
    state, _ = new_game(load_map(5), rng)
    for _ in range(max_steps):
        if state.phase is Phase.FINISHED:
            break
        for action in candidates(state, rng):
            try:
                state, _ = apply(state, action, rng)
            except IllegalAction:
                continue
            check_invariants(state)
            break
        else:
            pytest.fail(f"aucune action légale trouvée : {state.phase}, {state.battle}")
    return state


@pytest.mark.parametrize("seed", range(12))
def test_random_playout_keeps_invariants(seed: int) -> None:
    state = play(seed)
    assert state.cycle >= 1
