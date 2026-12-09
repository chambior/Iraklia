"""État de partie de référence pour le client C++ (client/tests/data/state_p1.json).

Régénérer : `python -m tests.state_fixture` depuis server/ ; un test vérifie qu'il est à jour."""

import json
import random
from pathlib import Path

from iraklia.board import load_map
from iraklia.engine import IllegalAction, apply, new_game
from iraklia.pathfinding import army_destinations, reachable_in
from iraklia.serial import state_view
from iraklia.state import GameState

from .test_playout import candidates

DATA = Path(__file__).parents[2] / "client" / "tests" / "data"
FIXTURE = DATA / "state_p1.json"
PATHS = DATA / "paths.json"


def _final_state() -> GameState:
    rng = random.Random(7)
    state, _ = new_game(load_map(5), rng)
    for _ in range(260):
        for action in candidates(state, rng):
            try:
                state, _ = apply(state, action, rng)
            except IllegalAction:
                continue
            break
    return state


def build() -> str:
    return json.dumps(state_view(_final_state(), 1), sort_keys=True, indent=1) + "\n"


def build_paths() -> str:
    """Pour chaque flotte et chaque île de troupes : ce que le serveur juge atteignable."""
    state = _final_state()
    board = state.board
    result: dict[str, list[dict[str, object]]] = {"fleets": [], "armies": []}
    for pos, (player, _) in sorted(state.fleets.items()):
        enemies = [p for p, (o, _) in state.fleets.items() if o != player]
        reach = reachable_in(board, pos, 3, enemies)
        result["fleets"].append(
            {
                "player": player,
                "from": list(pos),
                "reach": sorted([list(c) for c in reach]),
                "lengths": [len(reach[c]) for c in sorted(reach)],  # plus courts chemins
            }
        )
    for island, (player, _) in sorted(state.troops.items()):
        own = [p for p, (o, _) in state.fleets.items() if o == player]
        dests = army_destinations(board, own, island)
        result["armies"].append({"player": player, "from": island, "to": sorted(dests)})
    return json.dumps(result, sort_keys=True, indent=1) + "\n"


if __name__ == "__main__":
    FIXTURE.write_text(build(), encoding="utf-8", newline="\n")
    PATHS.write_text(build_paths(), encoding="utf-8", newline="\n")
