"""Serveur de développement avec une situation de jeu préparée (à lancer par tools/dev_game.py --scenario).

Scénarios :
- poseidon : le dernier joueur (vous, qui rejoignez après les robots) joue Poséidon dès le départ, avec
  une pile de 5 navires au large, un navire isolé à ramasser deux cases plus loin et de quoi payer.

Exécuté avec le python du serveur ; le jeu lui-même n'est pas modifié, seul l'état de départ l'est.
"""

from __future__ import annotations

import argparse
import sys
from dataclasses import replace

from iraklia import lobby, server
from iraklia.cards import God
from iraklia.hexgrid import Hex
from iraklia.state import Bid, GameState, Phase, PlayerState, TurnState


def free_open_sea(state: GameState) -> list[Hex]:
    """Cases de mer sans flotte, dont au moins quatre voisines sont libres, du centre vers le bord."""
    xs = [h.x for h in state.board.sea]
    ys = [h.y for h in state.board.sea]
    cx, cy = sum(xs) / len(xs), sum(ys) / len(ys)
    ok = [
        h for h in state.board.sea
        if h not in state.fleets and sum(n in state.board.sea and n not in state.fleets for n in h.neighbors()) >= 4
    ]
    return sorted(ok, key=lambda h: (h.x - cx) ** 2 + (h.y - cy) ** 2)


def poseidon(state: GameState) -> GameState:
    me = state.player_count
    open_sea = free_open_sea(state)
    stack = open_sea[0]
    single = next((h for h in open_sea if h.distance(stack) == 2), open_sea[1])
    fleets = dict(state.fleets)
    fleets[stack] = (me, 5)
    fleets[single] = (me, 1)
    gods = [God.POSEIDON, God.ZEUS, God.ATHENA, God.ARES]
    order: list[tuple[int, God]] = [(me, God.POSEIDON)]
    others = [p for p in range(1, state.player_count + 1) if p != me]
    for player, god in zip(others, gods[1:], strict=False):
        order.append((player, god))
    for player in others[len(gods) - 1:]:
        order.append((player, God.APOLLO))
    bids = {god: Bid(player, 1) for player, god in order if god is not God.APOLLO}
    apollo = tuple(p for p, g in order if g is God.APOLLO)
    return replace(
        state,
        phase=Phase.ACTIONS,
        fleets=fleets,
        players=tuple(PlayerState(p.id, 30, p.priests, p.philosophers) for p in state.players),
        action_order=tuple(order),
        action_cursor=0,
        bids=bids,
        apollo_order=apollo,
        turn=TurnState(),
        gods_visible=tuple(gods),
        gods_hidden=(),
    )


SCENARIOS = {"poseidon": poseidon}


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--scenario", choices=sorted(SCENARIOS), required=True)
    args, rest = parser.parse_known_args()
    build = SCENARIOS[args.scenario]
    real_new_game = lobby.new_game

    def patched(board, rng):  # type: ignore[no-untyped-def]
        state, events = real_new_game(board, rng)
        return build(state), events

    lobby.new_game = patched
    sys.argv = [sys.argv[0], *rest]
    server.main()


if __name__ == "__main__":
    main()
