"""Un bot d'Iraklia qui joue sur le serveur comme un joueur ordinaire.

La connexion (WebSocket + MessagePack) réutilise le protocole du serveur (server/src/iraklia) ; les
décisions sont prises par `iraklia-netbot` (C++, bots/src/netbot_main.cpp), qui ne voit que la vue
du joueur. À lancer depuis la racine du dépôt, avec le Python du serveur :

    server\\.venv\\Scripts\\python.exe bots/tools/netbot.py --url ws://127.0.0.1:39039 --room duel1 --players 2
"""

from __future__ import annotations

import argparse
import asyncio
import json
import logging
import subprocess
import sys
import time
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "server" / "src"))

from websockets.asyncio.client import connect  # noqa: E402

from iraklia.protocol import (  # noqa: E402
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

log = logging.getLogger("netbot")

DEFAULT_BOT = {
    # réglés par nombre de joueurs (docs/bots.md, « Entraînement par nombre de joueurs ») ; bot « plan » avec risques
    # (« Après la partie test 1.0.7 ») : 71,5 % contre look à 2 joueurs, 41,7 % à 3, égal à 4-5 mais sans Apollon tôt ;
    # 2 à 5 joueurs : combats jugés en moyenne sur six tirages (drapeau 32, « Hostilité, combats en moyenne »)
    # 2 joueurs depuis le 26/12/2026 : enchère cherchée (drapeau 128) et réseau value-v9, 69,8 % sur 400 parties contre
    # l'ancien défaut (docs/bots-encheres.md). Pour revenir en arrière :
    # "plan:100000:43@bots/weights/tuned-n2.json#bots/weights/value-v7.bin"
    2: "plan:100000:171@bots/weights/tuned-n2.json#bots/weights/value-v9.bin",
    3: "plan:100000:43@bots/weights/tuned-n3.json#bots/weights/value-v8.bin",
}
OTHER_BOT = "plan:100000:43@bots/weights/tuned-v3.json#bots/weights/value-v3.bin"


class Brain:
    """Le processus C++ : une ligne JSON envoyée, une ligne JSON reçue."""

    def __init__(self, exe: Path) -> None:
        self.proc = subprocess.Popen(
            [str(exe)],
            cwd=ROOT,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            text=True,
            encoding="utf-8",
        )

    def ask(self, message: dict[str, Any]) -> dict[str, Any]:
        assert self.proc.stdin and self.proc.stdout
        self.proc.stdin.write(json.dumps(message) + "\n")
        self.proc.stdin.flush()
        line = self.proc.stdout.readline()
        if not line:
            raise RuntimeError("iraklia-netbot s'est arrêté")
        result: dict[str, Any] = json.loads(line)
        return result

    def close(self) -> None:
        if self.proc.stdin:
            self.proc.stdin.close()
        self.proc.wait(timeout=5)


async def play(args: argparse.Namespace) -> None:
    brain = Brain(args.exe)
    bot = args.bot or DEFAULT_BOT.get(args.players, OTHER_BOT)
    seat = 0
    rules: dict[str, Any] | None = None  # variantes du salon (Joined) ; absentes : règles par défaut
    board: dict[str, Any] | None = None
    pending: list[Update] = []  # mises à jour reçues avant la carte
    loop = asyncio.get_running_loop()

    async def think(message: dict[str, Any]) -> dict[str, Any] | None:
        start = time.monotonic()
        answer = await loop.run_in_executor(None, brain.ask, message)
        action: dict[str, Any] | None = answer.get("action")
        if action is not None:
            spent = time.monotonic() - start
            if spent < args.delay:
                await asyncio.sleep(args.delay - spent)
            log.info("coup : %s", json.dumps(action, ensure_ascii=False))
        return action

    async with connect(args.url) as ws:
        await ws.send(encode(Join(args.room, args.name, args.players, args.token)))
        await ws.send(encode(GetBoard(args.players)))
        async for raw in ws:
            if not isinstance(raw, bytes):
                continue
            msg = decode(raw)
            action: dict[str, Any] | None = None
            match msg:
                case Joined(seat=s, rules=r):
                    seat = s
                    rules = r
                    log.info("assis au siège %d du salon %s", seat, args.room)
                case BoardMessage(board=data):
                    board = data
                    brain.ask({"board": board, "seat": seat, "bot": bot, "rules": rules})
                    for update in pending:
                        action = await think({"events": update.events, "state": update.state})
                    pending.clear()
                case Update(events=events, state=state):
                    if board is None or seat == 0:
                        pending.append(msg)
                        continue
                    action = await think({"events": events, "state": state})
                    if state.get("phase") == "finished":
                        log.info("partie terminée, gagnants %s", state.get("winners"))
                        break
                case Error(reason=reason):
                    log.warning("refusé : %s", reason)
                    if board is not None:
                        action = await think({"error": reason})
                case _:
                    pass
            if action is not None:
                await ws.send(encode(ActionMessage(action)))
    brain.close()


def main() -> None:
    parser = argparse.ArgumentParser(description="Bot d'Iraklia sur le serveur")
    parser.add_argument("--url", default="ws://127.0.0.1:39039")
    parser.add_argument("--room", default="duel1")
    parser.add_argument("--players", type=int, default=2)
    parser.add_argument("--name", default="robot-look")
    parser.add_argument("--token", default=None, help="jeton du siège à reprendre (partie reprise par le serveur)")
    parser.add_argument("--bot", default=None, help="nom du bot (make_bot), défaut selon le nombre de joueurs")
    parser.add_argument("--delay", type=float, default=1.0, help="durée minimale d'un coup (s)")
    parser.add_argument(
        "--exe", type=Path, default=ROOT / "build-core" / "bin" / "Release" / "iraklia-netbot.exe"
    )
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(message)s")
    asyncio.run(play(args))


if __name__ == "__main__":
    main()
