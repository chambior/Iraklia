"""Les traces du cœur C++ (core/tests/data) doivent refléter le moteur Python actuel."""

import random

from iraklia.board import load_map
from iraklia.engine import new_game

from .core_trace import CYCLE_TRACES, GAME_TRACES, TRACES, build, build_cycle, build_games, snapshot


def test_offerings_traces_are_current() -> None:
    assert TRACES.read_text(encoding="utf-8") == build(), (
        "régénérer avec : python -m tests.core_trace (depuis server/)"
    )


def test_cycle_traces_are_current() -> None:
    assert CYCLE_TRACES.read_text(encoding="utf-8") == build_cycle(), (
        "régénérer avec : python -m tests.core_trace (depuis server/)"
    )


def test_game_traces_are_current() -> None:
    assert GAME_TRACES.read_text(encoding="utf-8") == build_games(), (
        "régénérer avec : python -m tests.core_trace (depuis server/)"
    )


def test_snapshot_is_complete_for_a_fresh_game() -> None:
    state, _ = new_game(load_map(5), random.Random(1))
    data = snapshot(state)
    assert data["cycle"] == 1 and data["phase"] == "offerings"
    assert len(data["players"]) == 5 and len(data["island_owner"]) == 13
    assert data["displaced"] is None and data["battle"] is None
