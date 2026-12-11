"""Mesure la vitesse du moteur et la largeur de l'arbre de jeu (parties jouées au hasard).

    cd server && .venv\\Scripts\\activate
    python ../tools/bench_engine.py --players 5 --games 5 --max-cycles 15

Sert à décider si le moteur Python suffit pour un bot à recherche (voir la discussion sur MCTS) :
on lit « apply/s » (coups simulables par seconde) et le nombre moyen de coups légaux par phase.
"""

from __future__ import annotations

import argparse
import random
import time
from collections import defaultdict

from iraklia.board import load_map
from iraklia.engine import Action, EndTurn, apply, new_game
from iraklia.legal import current_player, legal_actions
from iraklia.state import GameState, Phase


def pick(state: GameState, actions: list[Action], rng: random.Random) -> Action:
    """Au hasard, mais en finissant son tour assez vite pour que la partie avance."""
    ends = [a for a in actions if isinstance(a, EndTurn)]
    if state.phase is Phase.ACTIONS and state.battle is None and rng.random() < 0.35:
        return rng.choice(ends)
    return rng.choice(actions)


def label(state: GameState) -> str:
    if state.phase is Phase.OFFERINGS:
        return "offrandes"
    if state.battle is not None:
        return "combat"
    return f"tour {state.action_order[state.action_cursor][1]}"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--players", type=int, default=5)
    parser.add_argument("--games", type=int, default=5)
    parser.add_argument("--max-cycles", type=int, default=15)
    parser.add_argument("--seed", type=int, default=1)
    args = parser.parse_args()

    board = load_map(args.players)
    legal_time = apply_time = 0.0
    moves = 0
    widths: dict[str, list[int]] = defaultdict(list)
    finished = 0
    for game in range(args.games):
        rng = random.Random(args.seed + game)
        state, _ = new_game(board, rng)
        while state.phase is not Phase.FINISHED and state.cycle <= args.max_cycles:
            assert current_player(state) is not None
            start = time.perf_counter()
            actions = legal_actions(state)
            legal_time += time.perf_counter() - start
            assert actions, f"aucun coup légal : {label(state)}"
            widths[label(state)].append(len(actions))
            action = pick(state, actions, rng)
            start = time.perf_counter()
            state, _ = apply(state, action, rng)
            apply_time += time.perf_counter() - start
            moves += 1
        finished += state.phase is Phase.FINISHED

    print(f"{args.games} parties, {moves} coups, {finished} terminées avant le cycle {args.max_cycles}")
    print(f"apply         : {moves / apply_time:10.0f} /s  ({apply_time / moves * 1e6:.0f} µs)")
    print(f"legal_actions : {moves / legal_time:10.0f} /s  ({legal_time / moves * 1e3:.2f} ms)")
    print(f"{'phase':<16}{'décisions':>10}{'moyenne':>9}{'max':>7}")
    for name, sizes in sorted(widths.items()):
        print(f"{name:<16}{len(sizes):>10}{sum(sizes) / len(sizes):>9.0f}{max(sizes):>7}")


if __name__ == "__main__":
    main()
