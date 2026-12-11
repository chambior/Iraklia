"""Serveur de développement avec une situation de jeu préparée (à lancer par tools/dev_game.py --scenario).

Scénarios :
- poseidon : le dernier joueur (vous, qui rejoignez après les robots) joue Poséidon dès le départ, avec
  une pile de 5 navires au large, un navire isolé à ramasser deux cases plus loin et de quoi payer.

Exécuté avec le python du serveur ; le jeu lui-même n'est pas modifié, seul l'état de départ l'est.
"""

from __future__ import annotations

import argparse
import json
import sys
from typing import Any

from iraklia import server
from iraklia._core import core
from iraklia.board import load_map
from iraklia.hexgrid import Hex


def free_open_sea(snap: dict[str, Any], players: int) -> list[Hex]:
    """Cases de mer sans flotte, dont au moins quatre voisines sont libres, du centre vers le bord."""
    sea = load_map(players).sea
    taken = {Hex(x, y) for x, y, _, _ in snap["fleets"]}
    xs = [h.x for h in sea]
    ys = [h.y for h in sea]
    cx, cy = sum(xs) / len(xs), sum(ys) / len(ys)
    ok = [
        h for h in sea
        if h not in taken and sum(n in sea and n not in taken for n in h.neighbors()) >= 4
    ]
    return sorted(ok, key=lambda h: (h.x - cx) ** 2 + (h.y - cy) ** 2)


def poseidon(snap: dict[str, Any]) -> None:
    """Modifie l'instantané de l'état de départ (format de iraklia_core)."""
    count = len(snap["players"])
    me = count
    open_sea = free_open_sea(snap, count)
    stack = open_sea[0]
    single = next((h for h in open_sea if h.distance(stack) == 2), open_sea[1])
    snap["fleets"] += [[stack.x, stack.y, me, 5], [single.x, single.y, me, 1]]
    gods = ["poseidon", "zeus", "athena", "ares"]
    order: list[tuple[int, str]] = [(me, "poseidon")]
    others = [p for p in range(1, count + 1) if p != me]
    for player, god in zip(others, gods[1:], strict=False):
        order.append((player, god))
    for player in others[len(gods) - 1:]:
        order.append((player, "apollo"))
    snap.update(
        phase="actions",
        players=[[30, priests, philosophers] for _, priests, philosophers in snap["players"]],
        action_order=[list(entry) for entry in order],
        action_cursor=0,
        bids=sorted([god, player, 1] for player, god in order if god != "apollo"),
        apollo_order=[p for p, g in order if g == "apollo"],
        turn=[0, 0],
        gods_visible=gods,
        gods_hidden=[],
        displaced=None,
    )


SCENARIOS = {"poseidon": poseidon}


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--scenario", choices=sorted(SCENARIOS), required=True)
    args, rest = parser.parse_known_args()
    build = SCENARIOS[args.scenario]
    real_start = core.start_game

    def patched(board: Any, seed: int) -> Any:
        state, events = real_start(board, seed)
        snap = json.loads(state.snapshot())
        build(snap)
        return core.state_from_snapshot(board, json.dumps(snap), seed), events

    core.start_game = patched
    sys.argv = [sys.argv[0], *rest]
    server.main()


if __name__ == "__main__":
    main()
