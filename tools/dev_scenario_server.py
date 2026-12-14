"""Serveur de développement avec une situation de jeu préparée (à lancer par tools/dev_game.py --scenario).

Scénarios :
- riche : offrandes du 1er cycle avec 60 PO pour chacun, et 3 Prêtres pour vous (mises au-delà de 10,
  cases payées par les Prêtres).
- poseidon : le dernier joueur (vous, qui rejoignez après les robots) joue Poséidon dès le départ, avec
  une pile de 5 navires au large, un navire isolé à ramasser deux cases plus loin et de quoi payer.
- annulation (1.0.5) : vous jouez Arès en premier avec 40 PO et 4 troupes sur une île ; piste Chimère,
  Griffon, Pégase ; défausse Parques et Sphinx. De quoi essayer Ctrl+Z et « Recommencer le tour » sur
  des coups annulables (recruter, construire, Chimère qui remélange, Sphinx) et les murs (Griffon, combat
  ouvert par Pégase).
- victoire (1.0.5) : à un coup de la victoire. Vous jouez Athéna en premier avec une Métropole déjà
  construite et 3 Philosophes : recruter le 4e (gratuit) fonde la seconde Métropole, la partie se
  gagne à la fin du cycle (écran de victoire).
- defaite (1.0.5) : un robot (joueur 1) a déjà deux Métropoles ; il gagne à la fin du cycle (écran de
  victoire d'un autre joueur, avec son pseudo). Vous jouez le premier dieu.
- surenchere (1.0.5, à 3 joueurs) : offrandes du 1er cycle, vous misez en premier, deux dieux visibles.
  Misez 1 sur le premier dieu de la piste : le premier robot prend l'autre dieu, le second, sans dieu
  libre, vous déloge (toast « délogé par… », assombrissement sur le dieu perdu).

Exécuté avec le python du serveur ; le jeu lui-même n'est pas modifié, seul l'état de départ l'est.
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


def riche(snap: dict[str, Any]) -> None:
    """Offrandes du 1er cycle : 60 PO pour tous, 3 Prêtres pour le dernier joueur (vous)."""
    count = len(snap["players"])
    snap["players"] = [
        [60, 3 if i == count - 1 else priests, philosophers]
        for i, (_, priests, philosophers) in enumerate(snap["players"])
    ]


def _without(cards: list[Any], *gone: str) -> list[Any]:
    return [c for c in cards if c not in gone]


def annulation(snap: dict[str, Any]) -> None:
    """Vous (dernier joueur) jouez Arès en premier : troupes, créatures et murs de l'annulation."""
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
    # autant de dieux visibles que la partie en prévoit (2 à 3 joueurs : le cycle suivant montre les cachés)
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
    """Offrandes : vous misez en premier, deux dieux visibles ; le dernier robot devra vous déloger."""
    count = len(snap["players"])
    me = count
    visible = snap["gods_visible"][:2]
    snap["gods_visible"] = visible
    snap["gods_hidden"] = _without(["poseidon", "zeus", "athena", "ares"], *visible)
    snap["turn_order"] = [me] + [p for p in range(1, count + 1) if p != me]
    snap["bid_cursor"] = 0
    snap["players"] = [[10, 0, 0] for _ in range(count)]


def victoire(snap: dict[str, Any]) -> None:
    """Vous (dernier joueur) jouez Athéna en premier : une Métropole, 3 Philosophes ; le 4e gagne."""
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
    """Le joueur 1 (un robot) a deux Métropoles : la partie se termine à la fin du cycle, à son profit."""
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
    """Comme « annulation », avec la Dryade sur le dessus de la défausse (son illustration)."""
    annulation(snap)
    snap["creature_draw"] = _without(snap["creature_draw"], "dryad")
    snap["creature_discard"] = ["fates", "sphinx", "dryad"]  # la dernière est celle qu'on voit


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
    """Graine, nombre de joueurs et actions (champ "s" <= upto) d'un journal de partie du serveur."""
    seed, players, actions = 0, 0, []
    with open(path, encoding="utf-8") as f:
        for line in f:
            if not line.strip():
                continue
            entry = json.loads(line)
            if entry.get("kind") == "start":
                seed, players = int(entry["seed"]), int(entry["players"])
            elif "a" in entry:  # format compact des journaux déployés
                if int(entry["s"]) <= upto:
                    actions.append(entry["a"])
            # format de docs/game-logs.md (lignes "rejected" ignorées)
            elif entry.get("kind") == "action" and int(entry.get("seq", 0)) <= upto:
                actions.append(entry["action"])
            elif entry.get("kind") == "undo" and int(entry.get("seq", 0)) <= upto:
                actions.append({"_undo": len(entry["undone"])})  # annulation du tour (1.0.5)
    if not players:
        sys.exit(f"{path} : pas de ligne start")
    return seed, players, actions


def install_replay(path: str, upto: int, seat: int) -> int:
    """La partie démarre avec la graine du journal et ses actions rejouées jusqu'au coup `upto` (même
    hasard que la vraie partie) ; la place `seat` est gardée pour le premier joueur qui n'est pas un
    robot. Renvoie le nombre de joueurs du journal."""
    seed, players, actions = replay_log(path, upto)
    real_start = core.start_game

    def patched(board: Any, _seed: int, rules: str = "{}") -> Any:
        state, events = real_start(board, seed, rules)
        saved: list[Any] = []  # annulation : états d'avant les coups réversibles du dieu en cours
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
                # Journal d'avant la Métropole par conquête : on la fonde (premier choix légal) et on reprend.
                legal = json.loads(state.legal_actions())
                if not legal or legal[0].get("_") != "FoundMetropolis":
                    raise
                state.apply(json.dumps(legal[0]))
                print(f"rejeu : Métropole fondée d'office {legal[0]}", flush=True)
                state.apply(json.dumps(action))
                saved = []  # journal d'avant l'annulation du tour : rien à annuler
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
            if human:  # l'humain prend la place voulue : on cache les autres le temps du join
                others = [i for i, s in enumerate(self.seats) if s is None and i != seat - 1]
                for i in others:
                    self.seats[i] = held
                try:
                    return real_join(self, name, token)
                finally:
                    for i in others:
                        self.seats[i] = None
            self.seats[seat - 1] = held  # un robot ne prend pas la place gardée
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
    parser.add_argument("--replay", help="journal de partie du serveur (.jsonl) à rejouer")
    parser.add_argument("--upto", type=int, default=10**9, help="dernier coup rejoué (champ s)")
    parser.add_argument("--seat", type=int, default=0, help="place gardée pour l'humain")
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
