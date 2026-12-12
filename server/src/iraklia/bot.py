"""Robot de jeu réseau : un client WebSocket qui joue des coups légaux au hasard.

Sert à remplir un salon pour tester le client humain. Il ne voit que ce que le serveur envoie
à un joueur (la vue filtrée) et essaie des actions jusqu'à ce que le serveur en accepte une.

    python -m iraklia.bot --url ws://127.0.0.1:39039 --room salle --count 4
"""

from __future__ import annotations

import argparse
import asyncio
import logging
import random
from typing import Any

from websockets.asyncio.client import ClientConnection, connect

from .board import Board
from .protocol import (
    ActionMessage,
    BoardMessage,
    Error,
    GetBoard,
    Join,
    Joined,
    Update,
    decode,
    encode,
)

log = logging.getLogger("iraklia.bot")
MAX_ACTIONS_PER_TURN = 4


def _pairs(data: list[Any]) -> dict[Any, Any]:
    return {tuple(k) if isinstance(k, list) else k: v for k, v in data}


class Bot:
    def __init__(self, name: str, rng: random.Random | None = None, delay: float = 0.0) -> None:
        self.name = name
        self.delay = delay  # pause avant chaque coup, pour qu'un humain puisse suivre
        self.rng = rng or random.Random()
        self.seat = 0
        self.board: Board | None = None
        self.view: dict[str, Any] | None = None
        self.queue: list[dict[str, Any]] = []
        self._turn_key: tuple[Any, ...] | None = None
        self._acts = 0
        self.errors = 0

    # --- décision ---------------------------------------------------------------------------

    def _my_turn(self) -> bool:
        v = self.view
        if v is None or v["phase"] == "finished":
            return False
        if v.get("pending_metropolis"):  # Métropole à fonder après une conquête
            return bool(v["pending_metropolis"] == self.seat)
        if v["phase"] == "offerings":
            bidder = v["displaced"][0] if v["displaced"] else v["turn_order"][v["bid_cursor"]]
            return bool(bidder == self.seat)
        battle = v["battle"]
        if battle is not None:
            return bool(battle["deciding"] == self.seat)
        return bool(v["action_order"][v["action_cursor"]][0] == self.seat)

    def candidates(self) -> list[dict[str, Any]]:
        """Actions à essayer, de la plus intéressante à la moins intéressante."""
        v = self.view
        assert v is not None and self.board is not None
        me = self.seat
        if v.get("pending_metropolis"):
            return self.found_metropolis()
        if v["phase"] == "offerings":
            gold = next(p["gold"] for p in v["players"] if p["id"] == me)
            taken = set(v["bids"])
            free = [g for g in v["gods_visible"] if g not in taken]
            gods = free + [g for g in v["gods_visible"] if g in taken]
            self.rng.shuffle(free)
            out = [
                {"_": "PlaceBid", "player": me, "god": g, "amount": a}
                for g in gods
                for a in range(1, min(gold, 3) + 1)
            ]
            return out + [{"_": "PlaceBid", "player": me, "god": "apollo", "amount": 0}]
        if v["battle"] is not None:
            return [{"_": "Stand", "player": me}]
        god = v["action_order"][v["action_cursor"]][1]
        owned = [i for i, o in _pairs(v["island_owner"]).items() if o == me]
        end: dict[str, Any] = {"_": "EndTurn", "player": me}
        first_apollo = next((i for i, (_, g) in enumerate(v["action_order"]) if g == "apollo"), -1)
        if god == "apollo" and first_apollo == v["action_cursor"] and owned:
            end["apollo_island"] = self.rng.choice(owned)
        if not owned or self._acts >= MAX_ACTIONS_PER_TURN:
            return [end]
        moves: list[dict[str, Any]] = []
        if god == "poseidon":
            coast = [
                list(c)
                for c in self.board.sea
                if any(n in self.board.land and self.board.land[n] in owned for n in c.neighbors())
            ]
            moves = [{"_": "RecruitFleets", "player": me, "seas": [self.rng.choice(coast)]}]
        elif god == "ares":
            moves = [{"_": "RecruitTroops", "player": me, "islands": [self.rng.choice(owned)]}]
            mine = [i for i, (o, _) in _pairs(v["troops"]).items() if o == me]
            if mine:
                target = self.rng.choice(list(self.board.islands))
                moves.insert(
                    0,
                    {
                        "_": "MoveTroops",
                        "player": me,
                        "origin": self.rng.choice(mine),
                        "destination": target,
                        "count": 1,
                    },
                )
        elif god == "zeus":
            moves = [{"_": "RecruitPriests", "player": me, "count": 1}]
        elif god == "athena":
            moves = [{"_": "RecruitPhilosophers", "player": me, "count": 1}]
        if god in ("poseidon", "ares", "zeus", "athena"):
            building = {"island": self.rng.choice(owned), "slot": 0}
            moves.append({"_": "Build", "player": me, **building})
        self.rng.shuffle(moves)
        return [*moves, end]

    def found_metropolis(self) -> list[dict[str, Any]]:
        """Une conquête a réuni les 4 types : la Métropole sur une de nos îles, en retirant le
        premier bâtiment trouvé de chaque type (toujours 4 emplacements, donc jamais ambigu)."""
        v = self.view
        assert v is not None
        me = self.seat
        owned = [i for i, o in _pairs(v["island_owner"]).items() if o == me]
        first: dict[str, list[int]] = {}
        for island, slots in _pairs(v.get("buildings", [])).items():
            if island not in owned:
                continue
            for slot, kind in enumerate(slots):
                if kind in ("port", "fortress", "temple", "university"):
                    first.setdefault(kind, [island, slot])
        remove = list(first.values())
        islands = list(owned)
        self.rng.shuffle(islands)
        return [
            {"_": "FoundMetropolis", "player": me, "metropolis_island": i, "remove": remove}
            for i in islands
        ]

    # --- boucle -----------------------------------------------------------------------------

    def on_update(self, update: Update) -> None:
        self.view = update.state
        v = self.view
        key = (v["cycle"], v["phase"], v["action_cursor"], v["bid_cursor"], bool(v["battle"]))
        if key != self._turn_key:
            self._turn_key, self._acts = key, 0
        else:
            self._acts += 1
        self.queue = self.candidates() if self._my_turn() and self.board else []

    async def run(self, url: str, room: str, players: int = 5) -> None:
        async with connect(url) as ws:
            await ws.send(encode(Join(room, self.name, players)))
            await ws.send(encode(GetBoard(players)))
            async for raw in ws:
                if not isinstance(raw, bytes):
                    continue
                if await self._handle(ws, decode(raw)):
                    return

    async def _handle(self, ws: ClientConnection, msg: object) -> bool:
        match msg:
            case Joined(seat=seat):
                self.seat = seat
            case BoardMessage(board=data):
                self.board = Board.from_dict(data)
                if self.view is not None and self._my_turn():
                    self.queue = self.candidates()
            case Update():
                self.on_update(msg)
                if self.view and self.view["phase"] == "finished":
                    log.info("%s : partie terminée, gagnants %s", self.name, self.view["winners"])
                    return True
            case Error():
                self.errors += 1
            case _:
                return False
        if self.queue:
            if self.delay:
                await asyncio.sleep(self.delay)
            await ws.send(encode(ActionMessage(self.queue.pop(0))))
        return False


async def run_bots(
    url: str,
    room: str,
    count: int,
    players: int = 5,
    seed: int | None = None,
    delay: float = 0.0,
) -> None:
    rng = random.Random(seed)
    bots = [Bot(f"robot{i + 1}", random.Random(rng.random()), delay) for i in range(count)]
    await asyncio.gather(*(b.run(url, room, players) for b in bots))


def main() -> None:
    parser = argparse.ArgumentParser(description="Robots de test pour un salon Iraklia")
    parser.add_argument("--url", default="ws://127.0.0.1:39039")
    parser.add_argument("--room", default="salle")
    parser.add_argument("--count", type=int, default=4, help="nombre de robots à lancer")
    parser.add_argument("--players", type=int, default=5, help="places du salon")
    parser.add_argument("--seed", type=int, default=None)
    parser.add_argument("--delay", type=float, default=0.6, help="pause entre deux coups (s)")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO)
    asyncio.run(run_bots(args.url, args.room, args.count, args.players, args.seed, args.delay))


if __name__ == "__main__":  # pragma: no cover
    main()
