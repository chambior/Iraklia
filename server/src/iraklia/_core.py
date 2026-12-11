"""Le cœur de règles C++ (module `iraklia_core`, voir docs/adr/0003-coeur-cpp.md).

Le module se compile avec CMake (voir CLAUDE.md). S'il n'est pas installé, on le cherche dans le
dossier de compilation du dépôt, ce qui permet de lancer le serveur et les tests depuis un clone.
"""

from __future__ import annotations

import sys
from functools import cache
from importlib import resources
from importlib.util import find_spec
from pathlib import Path


def _use_build_directory() -> None:  # pragma: no cover  (dépend de l'installation)
    """Pas installé : on cherche le module dans le dossier de compilation du dépôt."""
    if find_spec("iraklia_core") is not None:
        return
    root = Path(__file__).resolve().parents[3]
    for build in (root / "build-core" / "bindings" / "Release", root / "build-core" / "bindings"):
        if build.is_dir() and str(build) not in sys.path:
            sys.path.insert(0, str(build))
    if find_spec("iraklia_core") is None:
        raise ImportError(
            "le module C++ iraklia_core est introuvable : compilez-le avec "
            "`cmake -S core -B build-core -DIRAKLIA_BUILD_PYTHON=ON -DPython_EXECUTABLE=<python>` "
            "puis `cmake --build build-core --config Release --target iraklia_core`"
        )


_use_build_directory()

import iraklia_core as core  # noqa: E402

__all__ = ["core", "load_board"]


@cache
def load_board(players: int) -> core.Board:
    """La carte du cœur pour `players` joueurs (celle du dossier `iraklia/maps`)."""
    with resources.as_file(resources.files("iraklia.maps") / f"{players}p.json") as path:
        return core.Board.load(str(path))
