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

import pytest

from iraklia.board import load_map
from iraklia.engine import new_game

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
