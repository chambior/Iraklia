"""The C++ server against the Python one: same messages in, same answers out, same logs.

    python server/native/tests/compare.py <iraklia-server executable> [--games N] [--moves N]

Needs the Python server (server/, with the core's module). Each game starts from a log written by
the Python server's own code; both servers resume it, then every message is sent to both: legal and
illegal moves, undos, colours, broken messages, reconnections. Answers must be equal for every
player, then the logs too. Last, each server resumes the other's log.
"""

from __future__ import annotations

import argparse
import asyncio
import json
import os
import random
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
from typing import Any

import msgpack
from websockets.asyncio.client import ClientConnection, connect
from websockets.exceptions import ConnectionClosed

from iraklia.gamelog import file_recorders
from iraklia.lobby import LobbyError, Room

ROOT = Path(__file__).resolve().parents[3]


def free_port() -> int:
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return int(s.getsockname()[1])


class Server:
    def __init__(self, command: list[str], logs: Path) -> None:
        self.command, self.logs = command, logs
        self.output = logs.with_suffix(".out")
        self.start()

    def start(self) -> None:
        self.port = free_port()
        self.process = subprocess.Popen(
            [*self.command, "--port", str(self.port), "--game-logs", str(self.logs)],
            stderr=self.output.open("ab"),
            env=os.environ | {"PYTHONPATH": os.pathsep.join(sys.path), "PYTHONIOENCODING": "utf-8"},
            creationflags=getattr(subprocess, "CREATE_NEW_PROCESS_GROUP", 0),
        )
        for _ in range(200):
            try:
                socket.create_connection(("127.0.0.1", self.port), 0.2).close()
                return
            except OSError:
                time.sleep(0.05)
        raise SystemExit(f"{self.command[0]} does not start:\n{self.output.read_text('utf-8')}")

    def stop(self) -> int:
        self.process.send_signal(signal.CTRL_BREAK_EVENT if os.name == "nt" else signal.SIGTERM)
        return self.process.wait(10)

    def kill(self) -> None:
        self.process.kill()
        self.process.wait()

    def connect(self) -> Any:
        return connect(f"ws://127.0.0.1:{self.port}", max_size=None)


def msg(kind: str, **fields: Any) -> bytes:
    return msgpack.packb({"v": 1, "type": kind, **fields})  # type: ignore[no-any-return]


async def answers(ws: ClientConnection) -> list[Any]:
    """Everything received up to now: a ping is answered after what came before it."""
    mark = random.getrandbits(40)
    await ws.send(msg("ping", seq=mark))
    out = []
    while True:
        m = msgpack.unpackb(await asyncio.wait_for(ws.recv(), 20), strict_map_key=False)
        if m == {"v": 1, "type": "pong", "seq": mark}:
            return out
        out.append(m)


async def everyone_answers(side: list[ClientConnection], sender: int) -> list[list[Any]]:
    """What each client received. The sender is asked first: the server reads each connection on
    its own, so another client's ping could be answered before the sender's message is read."""
    first = await answers(side[sender])
    return [first if i == sender else await answers(ws) for i, ws in enumerate(side)]


def same(a: Any, b: Any, what: str) -> None:
    if a != b:
        text = [json.dumps(x, ensure_ascii=False, sort_keys=True, default=repr) for x in (a, b)]
        at = next(
            (i for i, (x, y) in enumerate(zip(*text, strict=False)) if x != y), min(map(len, text))
        )
        lo = max(0, at - 200)
        raise SystemExit(
            f"DIFFERENT: {what}\n  python: …{text[0][lo : at + 200]}"
            f"\n  c++   : …{text[1][lo : at + 200]}"
        )


def lines(folder: Path) -> list[dict[str, Any]]:
    """The logs without what cannot be equal: times and file names."""
    out = []
    for path in sorted(folder.glob("*.jsonl")):
        for raw in path.read_text("utf-8").splitlines():
            e = json.loads(raw)
            e.pop("t")
            if isinstance(
                e.get("action"), str
            ):  # unreadable action, as text: the order of its fields is free
                e["action"] = "".join(sorted(e["action"]))
            out.append(e)
    return out


def prepare(folder: Path, players: int, rng: random.Random, moves: int) -> Room:
    """A game in progress, written by the Python server's code."""
    room = Room(
        "salle", players, seed=rng.getrandbits(64), recorder=file_recorders(folder)("salle")
    )
    for i in range(players):
        room.join(f"{'robot' if i else 'Zoé'} {i}")
    room.start()
    for _ in range(moves):
        play(room, rng)
    room._recorder = None  # from now on, only the servers write
    room._undo.clear()  # as after a restart
    return room


def choose(room: Room, rng: random.Random) -> tuple[int, dict[str, Any]] | None:
    assert room.game is not None
    legal = json.loads(room.game.legal_actions())
    if not legal:
        return None
    kind = rng.choice(
        sorted({a["_"] for a in legal})
    )  # by kind: otherwise nearly always fleet moves
    return room.game.current_player, rng.choice([a for a in legal if a["_"] == kind])


def play(room: Room, rng: random.Random) -> None:
    if move := choose(room, rng):
        try:
            room.act(*move)
        except LobbyError:
            pass


def odd(rng: random.Random, player: int) -> bytes:
    """Messages that a client should not send."""
    deep: Any = 1
    for _ in range(30):
        deep = [deep]
    return rng.choice(
        [
            b"\xc1",
            b"",
            b"\x93\x01",
            msgpack.packb([1]),
            msgpack.packb({"v": 2, "type": "ping"}),
            msgpack.packb({"v": "l'é\n", "type": "ping"}),
            msgpack.packb({"type": "ping"}),
            msgpack.packb({1: 2}),
            msg("ping"),
            msg("ping", seq=True),
            msg("ping", seq=1.5),
            msg("ping", seq=2**63),
            msg("nope"),
            msg("pong", seq=1),
            msgpack.packb({"v": 1}),
            msgpack.packb({"v": 1, "type": ["a", None, 1.5, {"b": False}]}),
            msg("get_board", players=3),
            msg("get_board", players=9),
            msg("get_board", players=-1),
            msg("get_board", players="5"),
            msg("join", room="autre"),
            msg("join"),
            msg("join", room="x", token=3),
            msg("join", room="x", rules=[]),
            msg("undo", all=1),
            msg("undo"),
            msg("undo", all=True),
            msg("get_state"),
            msg("set_color", color="#8A40C8"),
            msg("set_color", color="#12ab9F", backdrop="light"),
            msg("set_color", color=""),
            msg("set_color", color="rouge"),
            msg("set_color", color="#ffffff", backdrop="rose"),
            msg("set_color"),
            msg("action"),
            msg("action", action=[]),
            msg("action", action={}),
            msg("action", action={"_": "EndTurn"}),
            msg("action", action={"_": "EndTurn", "player": player % 2 + 1}),
            msg("action", action={"_": "EndTurn", "player": player}),
            msg("action", action={"_": "Nope", "player": player}),
            msg("action", action={"_": "Nope", "player": player, "x": deep}),
            msg("action", action={"_": "PlaceBid", "player": player, "god": "zeus", "amount": -1}),
            msg("action", action={"_": "PlaceBid", "player": player, "god": "ares", "amount": 200}),
            msg(
                "action",
                action={"_": "PlaceBid", "player": player, "god": "ares", "amount": b"\x00'\xff"},
            ),
            msg("action", action={"_": "RecruitFleets", "player": player, "positions": [[99, 99]]}),
        ]
    )


async def game(exe: Path, seed: int, moves: int) -> str:
    rng = random.Random(seed)
    players = 2 + seed % 4
    base = Path(tempfile.mkdtemp(prefix="iraklia compare é "))
    kinds: dict[str, int] = {}
    room = prepare(base / "py", players, rng, rng.randrange(0, 200))
    shutil.copytree(base / "py", base / "cpp")
    commands = [[sys.executable, "-m", "iraklia.server"], [str(exe), "--no-update"]]
    servers = [Server(c, base / name) for c, name in zip(commands, ("py", "cpp"), strict=True)]
    try:
        for turn in range(2):
            sockets = [[await s.connect() for _ in range(players)] for s in servers]

            async def everyone(what: str, sender: int = 0, sockets: Any = sockets) -> list[Any]:
                """What each player received, from both servers; must be equal."""
                got = [await everyone_answers(side, sender) for side in sockets]
                same(got[0], got[1], what)
                return got[0]

            async def send(seat: int, data: bytes, what: str, sockets: Any = sockets) -> list[Any]:
                for side in sockets:
                    await side[seat].send(data)
                return await everyone(what, seat)

            for i in range(players):
                await send(i, msg("get_state"), "before join")
                await send(i, msg("join", room="salle", token="0" * 32), "wrong token")
                seat = room.seats[i]
                assert seat is not None
                got = await send(i, msg("join", room="salle", token=seat.token), f"join {i}")
                assert [m["type"] for m in got[i]] == ["joined", "update", "lobby"], got[i]
            for n in range(moves):
                where = f"seed {seed}, turn {turn}, message {n}"
                if rng.random() < 0.25:
                    i = rng.randrange(players)
                    data = odd(rng, i + 1)
                    got = await send(i, data, f"{where}: {data[:200]!r}")
                    follow(room, i + 1, data)
                elif move := choose(room, rng):
                    data = msg("action", action=move[1])
                    got = await send(move[0] - 1, data, f"{where}: {move[1]}")
                    follow(room, move[0], data)
                    for m in got[move[0] - 1]:
                        for e in m.get("events", []):
                            kinds[e["_"]] = kinds.get(e["_"], 0) + 1
                    if move[0] and rng.random() < 0.2:
                        data = msg("undo", all=rng.random() < 0.3)
                        await send(move[0] - 1, data, where + ": undo")
                        follow(room, move[0], data)
                else:
                    break
                if n == moves // 2:  # one player comes back on a new connection
                    for k, s in enumerate(servers):
                        await sockets[k][0].close()
                        sockets[k][0] = await s.connect()
                    await asyncio.sleep(0.2)  # the time to see that this player left
                    await everyone(where + ": player gone")
                    seat = room.seats[0]
                    assert seat is not None
                    await send(0, msg("join", room="salle", token=seat.token), where + ": back")
            for side in sockets:
                for ws in side:
                    await ws.close()
                    await asyncio.sleep(0.02)
            await asyncio.sleep(0.2)
            same(lines(base / "py"), lines(base / "cpp"), f"seed {seed}, turn {turn}: logs")
            servers[0].kill()
            assert servers[1].stop() == 0, "C++ server: exit code"
            assert room.game is not None
            if room.game.phase == "finished":
                break
            if turn == 0:  # each one resumes the other's log
                servers[0].logs, servers[1].logs = servers[1].logs, servers[0].logs
                room._undo.clear()
                for s in servers:
                    s.start()
        text = servers[1].output.read_text("utf-8")
        assert "ERROR" not in text, text[-3000:]
        for seat in room.seats:
            assert seat is not None and seat.token not in text, "seat token in the server's output"
    finally:
        for s in servers:
            s.kill()
    shutil.rmtree(base, ignore_errors=True)
    return f"seed {seed}: {players} players, {sum(kinds.values())} events of {len(kinds)} kinds"


def follow(room: Room, player: int, data: bytes) -> None:
    """Keeps our own copy of the game at the same point (to know the legal moves)."""
    try:
        m = msgpack.unpackb(data)
        if m["type"] == "action" and isinstance(m.get("action"), dict):
            room.act(player, m["action"])
        elif m["type"] == "undo" and isinstance(m.get("all", False), bool):
            room.undo(player, m.get("all", False))
    except (LobbyError, ValueError, TypeError, KeyError, msgpack.UnpackException):
        pass


async def network(exe: Path) -> str:
    """What happens around the games: a new lobby from scratch, and clients that behave badly."""
    base = Path(tempfile.mkdtemp(prefix="iraklia-compare-"))
    servers = [
        Server([sys.executable, "-m", "iraklia.server"], base / "py"),
        Server([str(exe), "--no-update"], base / "cpp"),
    ]
    try:
        seen = []
        for s in servers:
            got: list[Any] = []
            a, b, c = await s.connect(), await s.connect(), await s.connect()
            for ws, data in (
                (a, msg("join", room="a b", name="x")),
                (a, msg("join", room="n", name="x", players=7)),
                (a, msg("join", room="n", name="x", players=2, rules={"nope": 1})),
                (a, msg("join", room="n", name=" ", players=2)),
                (a, msg("join", room="n", name="é" * 25, players=2)),
                (a, msg("join", room="n", name="\u00a0Zoé ", players=2)),
                (a, msg("get_state")),
                (a, msg("undo")),
                (a, msg("action", action={"_": "EndTurn", "player": 1})),
                (a, msg("join", room="n", name="y")),
                (b, msg("join", room="n", name="Zoé")),
                (b, msg("join", room="n", name="robot")),
                (c, msg("join", room="n", name="late")),
            ):
                await ws.send(data)
                clients = [a, b, c]
                got.append(await everyone_answers(clients, clients.index(ws)))
            await a.send("text")
            got.append(await answers(a))
            await a.send([msg("ping", seq=5)[:4], msg("ping", seq=5)[4:]])  # in two frames
            got.append(await answers(a))
            for m in [
                m for step in got for one in step for m in (one if isinstance(one, list) else [one])
            ]:
                if m["type"] == "joined":
                    assert len(m.pop("token")) == 32
                if m["type"] == "update":  # another seed: another game
                    m["events"], m["state"] = [e["_"] for e in m["events"]][:1], sorted(m["state"])
            await b.send(b"\0" * (1 << 20) + b"\0")
            try:
                while True:
                    await b.recv()
            except ConnectionClosed as e:
                got.append(e.rcvd.code if e.rcvd else None)
            await asyncio.sleep(0.2)  # the time to see that this player left
            got.append(await answers(a))
            with socket.create_connection(("127.0.0.1", s.port)) as raw:
                raw.sendall(b"GET / HTTP/1.1\r\nHost: x\r\n\r\n")
                got.append(raw.recv(4096).split(b"\r\n")[0])
            seen.append(got)
        same(seen[0], seen[1], "network")

        # many clients at once, half of them gone without a word, and one that never reads
        s = servers[1]
        many = [await s.connect() for _ in range(150)]
        await asyncio.gather(*(ws.send(msg("get_board", players=5)) for ws in many))
        assert all([(await answers(ws))[0]["type"] == "board" for ws in many])
        for ws in many[::2]:
            ws.transport.abort()
        assert await answers(many[1]) == []
        # 128 MB of answers for someone who does not read them: the others are still served
        deaf = await s.connect()
        deaf.transport.pause_reading()

        async def flood() -> None:
            try:
                for _ in range(20000):
                    await deaf.send(msg("get_board", players=5))
            except ConnectionClosed:
                pass

        task = asyncio.create_task(flood())
        for _ in range(20):
            t = time.perf_counter()
            await answers(many[1])
            # one client's requests must not hold up the others
            assert time.perf_counter() - t < 0.5
            await asyncio.sleep(0.02)
        task.cancel()
        deaf.transport.abort()
        for ws in many[1::2]:
            await ws.close()
        assert s.stop() == 0
    finally:
        for s in servers:
            s.kill()
    shutil.rmtree(base, ignore_errors=True)
    return "network: ok"


def run_game(args: tuple[Path, int, int]) -> str:
    return asyncio.run(game(*args))


def main() -> None:
    parser = argparse.ArgumentParser(description=(__doc__ or "").splitlines()[0])
    parser.add_argument("exe", type=Path)
    parser.add_argument("--games", type=int, default=16)
    parser.add_argument("--moves", type=int, default=150, help="messages per game and per resume")
    parser.add_argument("--first", type=int, default=0, help="first seed")
    args = parser.parse_args()
    exe = args.exe.resolve()
    print(asyncio.run(network(exe)), flush=True)
    jobs = [(exe, seed, args.moves) for seed in range(args.first, args.first + args.games)]
    with ProcessPoolExecutor(min(4, os.cpu_count() or 1)) as pool:
        for line in pool.map(run_game, jobs):
            print(line, flush=True)
    print("ok")


if __name__ == "__main__":
    main()
