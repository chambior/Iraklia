"""Traces de référence pour le cœur de règles C++ (core/tests/data/offerings_traces.json).

Chaque trace est une partie jouée par le moteur Python : l'état initial, puis chaque action avec
ses événements et l'état obtenu. Le cœur C++ rejoue la même partie et doit trouver exactement les
mêmes états et événements : c'est le test différentiel (core/tests/test_trace.cpp).

Le hasard n'est pas reproductible d'un langage à l'autre (Mersenne Twister, algorithme de
`sample`) : on enregistre donc chaque tirage (`draws`) et le C++ les rejoue dans l'ordre.

Régénérer : `python -m tests.core_trace` depuis server/ ; un test vérifie qu'il est à jour.

Divergence assumée : `OfferingsPaid.payments` est trié par joueur (le moteur Python suit l'ordre
d'insertion des offrandes, sans signification de jeu).
"""

import json
import random
from dataclasses import replace
from pathlib import Path
from typing import Any

from iraklia.board import load_map
from iraklia.cards import ALL_CREATURES, MAIN_GODS, Creature, God
from iraklia.cycle import arrange_gods, refresh_creatures
from iraklia.engine import IllegalAction, PlaceBid, apply, new_game
from iraklia.events import Event, OfferingsPaid
from iraklia.serial import to_data
from iraklia.state import GameState, Phase

DATA = Path(__file__).parents[2] / "core" / "tests" / "data"
TRACES = DATA / "offerings_traces.json"
CYCLE_TRACES = DATA / "cycle_traces.json"

SCENARIOS = [(players, seed) for players in (2, 3, 4, 5) for seed in (1, 2, 3)]


class RecordingRandom(random.Random):
    """Un `random.Random` qui note chaque mélange (`sample`) et chaque dé (`choice`)."""

    def __init__(self, seed: int) -> None:
        super().__init__(seed)
        self.draws: list[dict[str, Any]] = []

    def sample(self, population, k, *, counts=None):  # type: ignore[no-untyped-def]
        assert counts is None and k == len(population), "seuls les mélanges complets sont gérés"
        indices = super().sample(range(len(population)), k)
        self.draws.append({"op": "shuffle", "perm": indices})
        return [population[i] for i in indices]

    def choice(self, seq):  # type: ignore[no-untyped-def]
        face = super().choice(seq)
        self.draws.append({"op": "die", "face": face})
        return face


def _name(value: Any) -> Any:
    return None if value is None else value.value


def snapshot(state: GameState) -> dict[str, Any]:
    """État complet, au format canonique partagé avec `iraklia::snapshot` (core/src/json_io.cpp)."""
    assert state.battle is None and not state.figurines and state.kraken is None
    return {
        "cycle": state.cycle,
        "phase": state.phase.value,
        "players": [[p.gold, p.priests, p.philosophers] for p in state.players],
        "island_owner": sorted([i, o] for i, o in state.island_owner.items()),
        "buildings": sorted([i, [_name(b) for b in slots]] for i, slots in state.buildings.items()),
        "extra_prosperity": sorted([i, n] for i, n in state.extra_prosperity.items() if n),
        "troops": sorted([i, owner, n] for i, (owner, n) in state.troops.items()),
        "fleets": sorted([pos.x, pos.y, owner, n] for pos, (owner, n) in state.fleets.items()),
        "turn_order": list(state.turn_order),
        "creature_track": [_name(c) for c in state.creature_track],
        "creature_draw": [_name(c) for c in state.creature_draw],
        "creature_discard": [_name(c) for c in state.creature_discard],
        "gods_visible": [g.value for g in state.gods_visible],
        "gods_hidden": [g.value for g in state.gods_hidden],
        "bids": sorted([g.value, b.player, b.amount] for g, b in state.bids.items()),
        "apollo_order": list(state.apollo_order),
        "bid_cursor": state.bid_cursor,
        "displaced": None
        if state.displaced is None
        else [state.displaced[0], state.displaced[1].value, state.displaced[2]],
        "action_order": [[p, g.value] for p, g in state.action_order],
        "action_cursor": state.action_cursor,
        "turn": [state.turn.recruited, state.turn.temple_discount_used],
        "battle": None,
        "figurines": [],
        "kraken": None,
        "winners": sorted(state.winners),
    }


def event_data(event: Event) -> dict[str, Any]:
    data = to_data(event)
    if isinstance(event, OfferingsPaid):
        data["payments"] = sorted(data["payments"])
    return data  # type: ignore[no-any-return]


def _random_bid(state: GameState, rng: random.Random) -> PlaceBid:
    """Une mise au hasard, souvent illégale : le C++ doit refuser les mêmes."""
    player = state.displaced[0] if state.displaced else state.turn_order[state.bid_cursor]
    if rng.random() < 0.3:
        return PlaceBid(player, God.APOLLO, 0 if rng.random() < 0.85 else 2)
    god = rng.choice([*state.gods_visible, *MAIN_GODS])  # parfois un dieu caché
    return PlaceBid(player, god, rng.randrange(0, 23))


def play(players: int, seed: int) -> dict[str, Any]:
    rng = RecordingRandom(seed)
    chooser = random.Random(seed * 1000 + players)
    state, events = new_game(load_map(players), rng)
    trace: dict[str, Any] = {
        "players": players,
        "seed": seed,
        "initial": {"state": snapshot(state), "events": [event_data(e) for e in events]},
        "steps": [],
    }
    failures = 0
    while state.phase is Phase.OFFERINGS:
        action = _random_bid(state, chooser)
        if failures > 25:  # garantit la fin de la phase
            action = PlaceBid(action.player, God.APOLLO, 0)
        try:
            state, events = apply(state, action, rng)
        except IllegalAction:
            failures += 1
            trace["steps"].append({"action": to_data(action), "ok": False})
            continue
        failures = 0
        trace["steps"].append(
            {
                "action": to_data(action),
                "ok": True,
                "events": [event_data(e) for e in events],
                "state": snapshot(state),
            }
        )
    trace["draws"] = rng.draws
    return trace


def build() -> str:
    traces = [play(players, seed) for players, seed in SCENARIOS]
    return json.dumps(traces, sort_keys=True, separators=(",", ":")) + "\n"


# --- fonctions du cycle ---------------------------------------------------------------------
# Les offrandes ne couvrent que le premier cycle : on rejoue séparément `arrange_gods` (rotations
# des dieux d'un cycle à l'autre) et `refresh_creatures` (piste, défausse, remélange) sur des
# entrées variées, en attendant que le C++ sache jouer plusieurs cycles.


def _names(items: Any) -> list[str | None]:
    return [_name(i) for i in items]


def _arrange_cases() -> list[dict[str, Any]]:
    cases = []
    for players in (2, 3, 4, 5):
        for seed in range(3):
            rng = RecordingRandom(seed)
            visible: tuple[God, ...] = ()
            hidden: tuple[God, ...] = ()
            for cycle in range(1, 8):
                rng.draws = []
                now_visible, now_hidden = arrange_gods(cycle, players, visible, hidden, rng)
                cases.append(
                    {
                        "kind": "arrange_gods",
                        "players": players,
                        "cycle": cycle,
                        "previous_visible": _names(visible),
                        "previous_hidden": _names(hidden),
                        "draws": rng.draws,
                        "visible": _names(now_visible),
                        "hidden": _names(now_hidden),
                    }
                )
                visible, hidden = now_visible, now_hidden
    return cases


def _refresh_cases() -> list[dict[str, Any]]:
    cases = []
    chooser = random.Random(2024)
    board = load_map(5)
    base, _ = new_game(board, random.Random(0))
    for index in range(200):
        pool = list(ALL_CREATURES)
        chooser.shuffle(pool)
        track: list[Creature | None] = [
            pool.pop() if chooser.random() < 0.6 else None for _ in range(3)
        ]
        draw = tuple(pool[: chooser.choice((0, 0, 1, 2, 5, 14))])
        rest = [c for c in pool if c not in draw]
        discard = tuple(rest[: chooser.choice((0, 1, 2, 5, 14))])
        cycle = chooser.randrange(1, 7)
        state = replace(
            base,
            cycle=cycle,
            creature_track=tuple(track),
            creature_draw=draw,
            creature_discard=discard,
        )
        rng = RecordingRandom(index)
        after = refresh_creatures(state, rng)
        cases.append(
            {
                "kind": "refresh_creatures",
                "cycle": cycle,
                "track": _names(track),
                "draw": _names(draw),
                "discard": _names(discard),
                "draws": rng.draws,
                "after": {
                    "track": _names(after.creature_track),
                    "draw": _names(after.creature_draw),
                    "discard": _names(after.creature_discard),
                },
            }
        )
    return cases


def build_cycle() -> str:
    cases = [*_arrange_cases(), *_refresh_cases()]
    return json.dumps(cases, sort_keys=True, separators=(",", ":")) + "\n"


if __name__ == "__main__":
    TRACES.write_text(build(), encoding="utf-8", newline="\n")
    CYCLE_TRACES.write_text(build_cycle(), encoding="utf-8", newline="\n")
