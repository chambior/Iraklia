"""État de partie de référence pour le client C++ (client/tests/data/state_p1.json).

Régénérer : `python -m tests.state_fixture` depuis server/ ; un test vérifie qu'il est à jour."""

import json
import random
from pathlib import Path

from iraklia.board import load_map
from iraklia.engine import IllegalAction, apply, new_game
from iraklia.serial import state_view

from .test_playout import candidates

FIXTURE = Path(__file__).parents[2] / "client" / "tests" / "data" / "state_p1.json"


def build() -> str:
    rng = random.Random(7)
    state, _ = new_game(load_map(5), rng)
    for _ in range(260):
        for action in candidates(state, rng):
            try:
                state, _ = apply(state, action, rng)
            except IllegalAction:
                continue
            break
    return json.dumps(state_view(state, 1), sort_keys=True, indent=1, ensure_ascii=False) + "\n"


if __name__ == "__main__":
    FIXTURE.write_text(build(), encoding="utf-8", newline="\n")
