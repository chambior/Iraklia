"""Development server with a prepared game situation (run through tools/dev_game.py --scenario).

Scenarios:
- riche: offerings of round 1 with 60 gold each, and 3 Priests for you (bids above 10,
  slots paid by the Priests).
- poseidon: the last player (you, joining after the bots) plays Poseidon from the start, with
  a stack of 5 ships out at sea, a lone ship to pick up two hexes away and enough gold to pay.
- annulation (1.0.5): you play Ares first with 40 gold and 4 troops on an island; track Chimera,
  Griffin, Pegasus; discard pile Fates and Sphinx. Lets you try Ctrl+Z and `Recommencer le tour` on
  undoable moves (recruit, build, Chimera reshuffling, Sphinx) and the walls (Griffin, battle
  opened by Pegasus).
- victoire (1.0.5): one move from victory. You play Athena first with a Metropolis already
  built and 3 Philosophers: recruiting the 4th (free) founds the second Metropolis, and the game
  is won at the end of the round (victory screen).
- defaite (1.0.5): a bot (player 1) already has two Metropolises; it wins at the end of the round
  (another player's victory screen, with their nickname). You play the first god.
- surenchere (1.0.5, 3 players): offerings of round 1, you bid first, two gods visible.
  Bid 1 on the first god of the track: the first bot takes the other god, the second, with no
  free god, outbids you (toast `délogé par…`, the lost god is dimmed).

Run with the server's python; the game itself is unchanged, only the starting state is.
"""

from __future__ import annotations

import argparse
import json
import sys
from typing import Any

from iraklia import lobby, server
from iraklia._core import core
from iraklia.board import load_map
from iraklia.hexgrid import Hex


def free_open_sea(snap: dict[str, Any], players: int) -> list[Hex]:
    """Sea hexes without a fleet, with at least four free neighbours, from the centre outwards."""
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
    """Edits the snapshot of the starting state (iraklia_core format)."""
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


def riche(snap: dict[str, Any]) -> None:
    """Offerings of round 1: 60 gold for everyone, 3 Priests for the last player (you)."""
    count = len(snap["players"])
    snap["players"] = [
        [60, 3 if i == count - 1 else priests, philosophers]
        for i, (_, priests, philosophers) in enumerate(snap["players"])
    ]


def _without(cards: list[Any], *gone: str) -> list[Any]:
    return [c for c in cards if c not in gone]


def annulation(snap: dict[str, Any]) -> None:
    """You (last player) play Ares first: troops, creatures and undo walls."""
    count = len(snap["players"])
    me = count
    mine = [island for island, owner in snap["island_owner"] if owner == me]
    enemy = next(island for island, owner in snap["island_owner"] if owner not in (0, me))
    home = mine[0]
    snap["troops"] = [t for t in snap["troops"] if t[0] != home] + [[home, me, 4]]
    track = ["chimera", "griffin", "pegasus"]
    discard = ["fates", "sphinx"]
    snap["creature_track"] = track
    snap["creature_discard"] = discard
    snap["creature_draw"] = _without(snap["creature_draw"], *track, *discard)
    for card in snap["creature_track"]:
        assert card not in snap["creature_draw"]
    # as many visible gods as the game expects (2 to 3 players: the next round shows the hidden ones)
    shown = len(snap["gods_visible"])
    gods = ["ares", *[g for g in ["poseidon", "athena", "zeus"]]][:shown]
    others = [p for p in range(1, count + 1) if p != me]
    order: list[tuple[int, str]] = [(me, "ares")]
    for player, god in zip(others, gods[1:], strict=False):
        order.append((player, god))
    for player in others[len(gods) - 1 :]:
        order.append((player, "apollo"))
    snap.update(
        phase="actions",
        players=[[40 if i == me - 1 else 20, 0, 0] for i in range(count)],
        action_order=[list(entry) for entry in order],
        action_cursor=0,
        bids=sorted([god, player, 1] for player, god in order if god != "apollo"),
        apollo_order=[p for p, g in order if g == "apollo"],
        turn=[0, 0],
        gods_visible=gods,
        gods_hidden=_without(["poseidon", "zeus", "athena", "ares"], *gods),
        displaced=None,
    )
    print(f"scénario annulation : troupes sur l'île {home}, île adverse visée par Pégase : {enemy}", flush=True)


def surenchere(snap: dict[str, Any]) -> None:
    """Offerings: you bid first, two gods visible; the last bot will have to outbid you."""
    count = len(snap["players"])
    me = count
    visible = snap["gods_visible"][:2]
    snap["gods_visible"] = visible
    snap["gods_hidden"] = _without(["poseidon", "zeus", "athena", "ares"], *visible)
    snap["turn_order"] = [me] + [p for p in range(1, count + 1) if p != me]
    snap["bid_cursor"] = 0
    snap["players"] = [[10, 0, 0] for _ in range(count)]


def victoire(snap: dict[str, Any]) -> None:
    """You (last player) play Athena first: one Metropolis, 3 Philosophers; the 4th wins."""
    count = len(snap["players"])
    me = count
    buildings = dict((island, slots) for island, slots in snap["buildings"])
    home = next(island for island, owner in snap["island_owner"] if owner == me)
    buildings[home] = ["metropolis"] + [None] * (len(buildings[home]) - 1)
    snap["buildings"] = [[island, slots] for island, slots in buildings.items()]
    shown = len(snap["gods_visible"])
    gods = ["athena", *[g for g in ["poseidon", "ares", "zeus"]]][:shown]
    others = [p for p in range(1, count + 1) if p != me]
    order: list[tuple[int, str]] = [(me, "athena")]
    for player, god in zip(others, gods[1:], strict=False):
        order.append((player, god))
    for player in others[len(gods) - 1 :]:
        order.append((player, "apollo"))
    snap.update(
        phase="actions",
        players=[[20, 0, 3] if i == me - 1 else [10, 0, 0] for i in range(count)],
        action_order=[list(entry) for entry in order],
        action_cursor=0,
        bids=sorted([god, player, 1] for player, god in order if god != "apollo"),
        apollo_order=[p for p, g in order if g == "apollo"],
        turn=[0, 0],
        gods_visible=gods,
        gods_hidden=_without(["poseidon", "zeus", "athena", "ares"], *gods),
        displaced=None,
    )


def defaite(snap: dict[str, Any]) -> None:
    """Player 1 (a bot) has two Metropolises: the game ends at the end of the round, in its favour."""
    count = len(snap["players"])
    me = count
    buildings = dict((island, slots) for island, slots in snap["buildings"])
    theirs = [island for island, owner in snap["island_owner"] if owner == 1][:2]
    for island in theirs:
        buildings[island] = ["metropolis"] + [None] * (len(buildings[island]) - 1)
    snap["buildings"] = [[island, slots] for island, slots in buildings.items()]
    gods = snap["gods_visible"]
    others = [p for p in range(1, count + 1) if p != me]
    order: list[tuple[int, str]] = [(me, gods[0])]
    for player, god in zip(others, gods[1:], strict=False):
        order.append((player, god))
    for player in others[len(gods) - 1 :]:
        order.append((player, "apollo"))
    snap.update(
        phase="actions",
        players=[[10, 0, 0] for _ in range(count)],
        action_order=[list(entry) for entry in order],
        action_cursor=0,
        bids=sorted([god, player, 1] for player, god in order if god != "apollo"),
        apollo_order=[p for p, g in order if g == "apollo"],
        turn=[0, 0],
        displaced=None,
    )


def dryade(snap: dict[str, Any]) -> None:
    """Like "annulation", with the Dryad on top of the discard pile (its artwork)."""
    annulation(snap)
    snap["creature_draw"] = _without(snap["creature_draw"], "dryad")
    snap["creature_discard"] = ["fates", "sphinx", "dryad"]  # the last one is the one shown


SCENARIOS = {
    "defaite": defaite,
    "dryade": dryade,
    "poseidon": poseidon,
    "riche": riche,
    "annulation": annulation,
    "surenchere": surenchere,
    "victoire": victoire,
}


def replay_log(path: str, upto: int) -> tuple[int, int, list[dict[str, Any]]]:
    """Seed, player count and actions (field "s" <= upto) of a server game log."""
    seed, players, actions = 0, 0, []
    with open(path, encoding="utf-8") as f:
        for line in f:
            if not line.strip():
                continue
            entry = json.loads(line)
            if entry.get("kind") == "start":
                seed, players = int(entry["seed"]), int(entry["players"])
            elif "a" in entry:  # compact format of deployed logs
                if int(entry["s"]) <= upto:
                    actions.append(entry["a"])
            # docs/game-logs.md format ("rejected" lines ignored)
            elif entry.get("kind") == "action" and int(entry.get("seq", 0)) <= upto:
                actions.append(entry["action"])
            elif entry.get("kind") == "undo" and int(entry.get("seq", 0)) <= upto:
                actions.append({"_undo": len(entry["undone"])})  # turn undo (1.0.5)
    if not players:
        sys.exit(f"{path} : pas de ligne start")
    return seed, players, actions


def install_replay(path: str, upto: int, seat: int) -> int:
    """The game starts with the log's seed and its actions replayed up to move `upto` (same
    randomness as the real game); seat `seat` is kept for the first player who is not a
    bot. Returns the log's player count."""
    seed, players, actions = replay_log(path, upto)
    real_start = core.start_game

    def patched(board: Any, _seed: int, rules: str = "{}") -> Any:
        state, events = real_start(board, seed, rules)
        saved: list[Any] = []  # undo: states before the current god's reversible moves
        for action in actions:
            if "_undo" in action:
                state.restore(saved[-action["_undo"]])
                del saved[-action["_undo"] :]
                continue
            before = state.copy()
            try:
                _, step = state.apply_turn(json.dumps(action))
                saved = [*saved, before] if step == "reversible" else []
            except Exception:
                # Log from before Metropolis-by-conquest: found it (first legal choice) and carry on.
                legal = json.loads(state.legal_actions())
                if not legal or legal[0].get("_") != "FoundMetropolis":
                    raise
                state.apply(json.dumps(legal[0]))
                print(f"rejeu : Métropole fondée d'office {legal[0]}", flush=True)
                state.apply(json.dumps(action))
                saved = []  # log from before turn undo: nothing to undo
        print(f"rejeu : {len(actions)} actions jouées, au tour du joueur {state.current_player}", flush=True)
        return state, events

    core.start_game = patched

    real_join = lobby.Room.join
    held = lobby.Seat("(réservé)", "")

    def join(self: lobby.Room, name: str, token: str | None = None) -> tuple[int, str]:
        if token is not None or self.started or not 1 <= seat <= self.players:
            return real_join(self, name, token)
        human = not name.strip().startswith("robot")
        if self.seats[seat - 1] is None:
            if human:  # the human takes the wanted seat: hide the others during the join
                others = [i for i, s in enumerate(self.seats) if s is None and i != seat - 1]
                for i in others:
                    self.seats[i] = held
                try:
                    return real_join(self, name, token)
                finally:
                    for i in others:
                        self.seats[i] = None
            self.seats[seat - 1] = held  # a bot does not take the kept seat
            try:
                return real_join(self, name, token)
            finally:
                self.seats[seat - 1] = None
        return real_join(self, name, token)

    lobby.Room.join = join  # type: ignore[method-assign]
    return players


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--scenario", choices=sorted(SCENARIOS))
    parser.add_argument("--replay", help="server game log (.jsonl) to replay")
    parser.add_argument("--upto", type=int, default=10**9, help="last move replayed (field s)")
    parser.add_argument("--seat", type=int, default=0, help="seat kept for the human")
    args, rest = parser.parse_known_args()
    if args.replay:
        install_replay(args.replay, args.upto, args.seat)
    elif args.scenario:
        build = SCENARIOS[args.scenario]
        real_start = core.start_game

        def patched(board: Any, seed: int, rules: str = "{}") -> Any:
            state, events = real_start(board, seed, rules)
            snap = json.loads(state.snapshot())
            build(snap)
            return core.state_from_snapshot(board, json.dumps(snap), seed), events

        core.start_game = patched
    else:
        sys.exit("--scenario ou --replay")
    sys.argv = [sys.argv[0], *rest]
    server.main()


if __name__ == "__main__":
    main()
