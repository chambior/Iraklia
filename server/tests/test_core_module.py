"""Le module Python du cœur C++ (bindings/). Sauté s'il n'est pas compilé.

cmake -S core -B build-core -DIRAKLIA_BUILD_PYTHON=ON -DPython_EXECUTABLE=<python du venv>
cmake --build build-core --config Release --target iraklia_core
"""

import importlib
import json
import os
import random
import sys
from pathlib import Path
from types import ModuleType
from typing import Any

import pytest

from iraklia.board import load_map
from iraklia.engine import apply, new_game
from iraklia.legal import legal_actions
from iraklia.serial import state_view, to_data
from iraklia.state import GameState, Phase

from .core_trace import snapshot

ROOT = Path(__file__).parents[2]
# Visual Studio range le module dans un sous-dossier par configuration, Make/Ninja non.
BUILDS = [ROOT / "build-core" / "bindings" / "Release", ROOT / "build-core" / "bindings"]
MAPS = ROOT / "server" / "src" / "iraklia" / "maps"


@pytest.fixture(scope="module")
def core() -> ModuleType:
    for build in BUILDS:
        if build.is_dir() and str(build) not in sys.path:
            sys.path.insert(0, str(build))
    if os.environ.get("IRAKLIA_REQUIRE_CORE"):  # en CI : un module absent est une erreur
        return importlib.import_module("iraklia_core")
    module = pytest.importorskip("iraklia_core")
    assert isinstance(module, ModuleType)
    return module


def test_new_game_through_the_binding(core: ModuleType) -> None:
    board = core.Board.load(str(MAPS / "5p.json"))
    assert board.players == 5
    state = core.new_game(board, 7)
    assert state.cycle == 1 and state.phase == "offerings"
    assert [state.gold(p) for p in range(1, 6)] == [7] * 5


def test_snapshot_has_the_same_fields_as_the_python_engine(core: ModuleType) -> None:
    state = core.new_game(core.Board.load(str(MAPS / "5p.json")), 1)
    python_state, _ = new_game(load_map(5), random.Random(1))
    assert set(json.loads(state.snapshot())) == set(snapshot(python_state))


def test_binding_errors_become_python_exceptions(core: ModuleType) -> None:
    with pytest.raises(RuntimeError):
        core.Board.load(str(MAPS / "absente.json"))
    state = core.new_game(core.Board.load(str(MAPS / "2p.json")), 3)
    with pytest.raises(IndexError):
        state.gold(3)


def _canonical(data: Any) -> Any:
    """Copie profonde ; les listes de paires venant de dictionnaires sont triées par l'appelant."""
    if isinstance(data, dict):
        return {k: _canonical(v) for k, v in data.items()}
    if isinstance(data, list):
        return [_canonical(v) for v in data]
    return data


def _normalized_view(view: dict[str, Any]) -> dict[str, Any]:
    view = _canonical(view)
    for key in ("island_owner", "buildings", "extra_prosperity", "fleets", "troops", "winners"):
        value = view[key]
        if isinstance(value, list):
            if key == "extra_prosperity":
                value = [pair for pair in value if pair[1]]
            view[key] = sorted(value, key=lambda item: json.dumps(item))
        elif key == "extra_prosperity":
            view[key] = {}
    return view


def _random_python_game(players: int, seed: int, steps: int) -> list[GameState]:
    """Des positions d'une partie jouée au hasard parmi les coups légaux de legal.py."""
    rng = random.Random(seed)
    state, _ = new_game(load_map(players), rng)
    seen = [state]
    for _ in range(steps):
        if state.phase is Phase.FINISHED:
            break
        actions = legal_actions(state)
        busy = [a for a in actions if type(a).__name__ != "EndTurn"]
        state, _ = apply(state, rng.choice(busy if busy and rng.random() < 0.93 else actions), rng)
        seen.append(state)
    return seen


@pytest.mark.parametrize("players", [2, 3, 4, 5])
def test_state_view_and_legal_actions_match_the_python_engine(
    core: ModuleType, players: int
) -> None:
    board = core.Board.load(str(MAPS / f"{players}p.json"))
    positions = _random_python_game(players, seed=players, steps=250)
    for state in positions:
        loaded = core.state_from_snapshot(board, json.dumps(snapshot(state)), 1)
        for viewer in range(players + 1):
            expected = _normalized_view(state_view(state, viewer or None))
            assert _normalized_view(json.loads(loaded.view(viewer))) == expected
        theirs = sorted(json.dumps(to_data(a), sort_keys=True) for a in legal_actions(state))
        mine = sorted(json.dumps(a, sort_keys=True) for a in json.loads(loaded.legal_actions()))
        assert mine == theirs


def test_apply_plays_a_whole_game_through_the_binding(core: ModuleType) -> None:
    board = core.Board.load(str(MAPS / "3p.json"))
    state = core.new_game(board, 11)
    chooser = random.Random(5)
    seen_events: set[str] = set()
    for _ in range(4000):
        if state.phase == "finished":
            break
        assert state.current_player in (1, 2, 3)
        actions = json.loads(state.legal_actions())
        busy = [a for a in actions if a["_"] != "EndTurn"]
        pick = chooser.choice(busy if busy and chooser.random() < 0.93 else actions)
        before = state.snapshot()
        events = json.loads(state.apply(json.dumps(pick)))
        seen_events.update(e["_"] for e in events)
        assert state.snapshot() != before
    assert state.phase == "finished" and state.current_player == 0
    assert json.loads(state.legal_actions()) == []
    assert {"CycleStarted", "BidPlaced", "ActionsStarted", "GameWon"} <= seen_events


def test_refused_actions_change_nothing_and_cost_no_dice(core: ModuleType) -> None:
    board = core.Board.load(str(MAPS / "2p.json"))
    state = core.new_game(board, 3)
    before, view_before = state.snapshot(), state.view(1)
    other = 3 - state.current_player  # pas au tour de ce joueur
    wrong_player = {"_": "PlaceBid", "player": other, "god": "zeus", "amount": 1}
    with pytest.raises(core.IllegalAction):
        state.apply(json.dumps(wrong_player))
    assert state.snapshot() == before and state.view(1) == view_before
    assert issubclass(core.IllegalAction, ValueError)
    for garbage in ("pas du json", json.dumps({"_": "Teleport"}), json.dumps({"player": 1})):
        with pytest.raises(ValueError):
            state.apply(garbage)
    with pytest.raises(IndexError):
        state.view(3)


def test_copies_and_seeds_are_independent(core: ModuleType) -> None:
    board = core.Board.load(str(MAPS / "2p.json"))
    first, second = core.new_game(board, 9), core.new_game(board, 9)
    assert first.snapshot() == second.snapshot()
    clone = first.copy()
    action = json.dumps(json.loads(first.legal_actions())[0])
    first.apply(action)
    assert clone.snapshot() == second.snapshot() != first.snapshot()
    assert core.new_game(board, 10).snapshot() != second.snapshot()
    with pytest.raises(ValueError):
        core.state_from_snapshot(board, "pas du json", 1)
    with pytest.raises(ValueError):
        core.state_from_snapshot(board, json.dumps({"cycle": 1}), 1)
