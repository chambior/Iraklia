"""The Python module of the C++ core (bindings/). Skipped if it is not built.

cmake -S core -B build-core -DIRAKLIA_BUILD_PYTHON=ON -DPython_EXECUTABLE=<venv python>
cmake --build build-core --config Release --target iraklia_core
"""

import importlib
import json
import os
import random
import sys
from pathlib import Path
from types import ModuleType

import pytest

ROOT = Path(__file__).parents[2]
# Visual Studio puts the module in a per-configuration subfolder, Make/Ninja do not.
BUILDS = [ROOT / "build-core" / "bindings" / "Release", ROOT / "build-core" / "bindings"]
MAPS = ROOT / "server" / "src" / "iraklia" / "maps"


@pytest.fixture(scope="module")
def core() -> ModuleType:
    for build in BUILDS:
        if build.is_dir() and str(build) not in sys.path:
            sys.path.insert(0, str(build))
    if os.environ.get("IRAKLIA_REQUIRE_CORE"):  # in CI: a missing module is an error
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


def test_snapshot_has_the_fields_of_the_recorded_traces(core: ModuleType) -> None:
    traces = json.loads((ROOT / "core" / "tests" / "data" / "game_traces.json").read_text("utf-8"))
    state = core.new_game(core.Board.load(str(MAPS / "5p.json")), 1)
    assert set(json.loads(state.snapshot())) == set(traces[0]["initial"]["state"])


def test_view_has_the_shape_the_client_reads(core: ModuleType) -> None:
    """The protocol view keeps the fields of the client's reference file."""
    reference = json.loads(
        (ROOT / "client" / "tests" / "data" / "state_p1.json").read_text("utf-8")
    )
    state = core.new_game(core.Board.load(str(MAPS / "5p.json")), 1)
    view = json.loads(state.view(1))
    assert set(view) == set(reference)
    assert set(view["players"][0]) == set(reference["players"][0])  # PlayerState
    assert set(view["turn"]) == set(reference["turn"])
    assert [p["gold"] is None for p in view["players"]] == [False, True, True, True, True]
    assert view["creature_draw"] == 16 and view["gods_hidden"] in (
        0,
        1,
    )  # numbers, not cards
    assert all(p["gold"] is None for p in json.loads(state.view(0))["players"])  # spectator


def test_binding_errors_become_python_exceptions(core: ModuleType) -> None:
    with pytest.raises(RuntimeError):
        core.Board.load(str(MAPS / "absente.json"))
    state = core.new_game(core.Board.load(str(MAPS / "2p.json")), 3)
    with pytest.raises(IndexError):
        state.gold(3)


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
    other = 3 - state.current_player  # not this player's turn
    wrong_player = {"_": "PlaceBid", "player": other, "god": "zeus", "amount": 1}
    with pytest.raises(core.IllegalAction) as refused:
        state.apply(json.dumps(wrong_player))
    # the French message, and the stable code clients translate (docs/protocol.md)
    assert str(refused.value) == "ce n'est pas à ce joueur de jouer"
    assert refused.value.code == "wrong_player"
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
