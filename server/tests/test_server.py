import asyncio
from collections.abc import Hashable
from pathlib import Path

import pytest
from websockets.asyncio.client import ClientConnection, connect
from websockets.asyncio.server import serve

from iraklia import server
from iraklia.board import Board
from iraklia.hub import Hub, Outgoing
from iraklia.protocol import (
    ActionMessage,
    BoardMessage,
    Error,
    GetBoard,
    Join,
    Joined,
    Message,
    Ping,
    Pong,
    Update,
    decode,
    encode,
)


async def _recv(ws: ClientConnection) -> bytes:
    data = await ws.recv()
    assert isinstance(data, bytes)
    return data


async def test_ping_pong() -> None:
    srv = await server.start("127.0.0.1", 0)
    port = srv.sockets[0].getsockname()[1]
    try:
        async with connect(f"ws://127.0.0.1:{port}") as ws:
            await ws.send(encode(Ping(7)))
            assert decode(await _recv(ws)) == Pong(7)
            await ws.send(b"\xc1")
            assert isinstance(decode(await _recv(ws)), Error)
    finally:
        srv.close()
        await srv.wait_closed()


async def test_get_board() -> None:
    srv = await server.start("127.0.0.1", 0)
    port = srv.sockets[0].getsockname()[1]
    try:
        async with connect(f"ws://127.0.0.1:{port}") as ws:
            await ws.send(encode(GetBoard(5)))
            reply = decode(await _recv(ws))
            assert isinstance(reply, BoardMessage)
            assert Board.from_dict(reply.board).players == 5
            await ws.send(encode(GetBoard(1)))
            assert isinstance(decode(await _recv(ws)), Error)
    finally:
        srv.close()
        await srv.wait_closed()


async def test_five_clients_play_the_first_bid_over_websocket() -> None:
    srv = await server.start("127.0.0.1", 0)
    port = srv.sockets[0].getsockname()[1]
    sockets: list[ClientConnection] = []
    try:
        for i in range(5):
            ws = await connect(f"ws://127.0.0.1:{port}")
            sockets.append(ws)
            await ws.send(encode(Join("salle", f"j{i}")))
            assert isinstance(decode(await _recv(ws)), Joined)
        # The 5th arrival starts the game: everyone gets an `update`.
        views = []
        for ws in sockets:
            while True:
                msg = decode(await _recv(ws))
                if isinstance(msg, Update):
                    views.append(msg)
                    break
        first = views[0].state["turn_order"][0]
        god = views[0].state["gods_visible"][0]
        await sockets[first - 1].send(
            encode(ActionMessage({"_": "PlaceBid", "player": first, "god": god, "amount": 1}))
        )
        for ws in sockets:
            while True:
                msg = decode(await _recv(ws))
                if isinstance(msg, Update) and msg.events:
                    assert msg.events[0]["_"] == "BidPlaced"
                    break
    finally:
        for ws in sockets:
            await ws.close()
        srv.close()
        await srv.wait_closed()


async def test_text_frames_are_refused() -> None:
    srv = await server.start("127.0.0.1", 0)
    port = srv.sockets[0].getsockname()[1]
    try:
        async with connect(f"ws://127.0.0.1:{port}") as ws:
            await ws.send("texte")
            assert decode(await _recv(ws)) == Error("binaire attendu", "protocol.binary_expected")
    finally:
        srv.close()
        await srv.wait_closed()


async def test_main_loop_serves_until_cancelled() -> None:
    task = asyncio.create_task(server._main("127.0.0.1", 0, None))
    await asyncio.sleep(0.2)
    task.cancel()
    with pytest.raises(asyncio.CancelledError):
        await task


def test_command_line_options(monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
    calls: list[tuple[str, int, Path | None]] = []

    async def fake_main(host: str, port: int, game_logs: Path | None) -> None:
        calls.append((host, port, game_logs))

    monkeypatch.setattr(server, "_main", fake_main)
    monkeypatch.setattr("sys.argv", ["iraklia-server"])
    server.main()
    monkeypatch.setattr(
        "sys.argv",
        ["iraklia-server", "--host", "0.0.0.0", "--port", "1234", "--game-logs", str(tmp_path)],
    )
    server.main()
    monkeypatch.setattr("sys.argv", ["iraklia-server", "--no-game-logs"])
    server.main()
    assert calls == [
        ("127.0.0.1", 39039, Path("logs/games")),
        ("0.0.0.0", 1234, tmp_path),
        ("127.0.0.1", 39039, None),
    ]


async def test_games_are_recorded_when_a_log_directory_is_given(tmp_path: Path) -> None:
    srv = await server.start("127.0.0.1", 0, tmp_path)
    port = srv.sockets[0].getsockname()[1]
    try:
        async with connect(f"ws://127.0.0.1:{port}") as ws:
            await ws.send(encode(Join("salle", "ana", 2)))
            assert isinstance(decode(await _recv(ws)), Joined)
    finally:
        srv.close()
        await srv.wait_closed()


async def test_replies_to_a_vanished_connection_are_dropped() -> None:
    class Ghost(Hub):
        def handle(self, conn: Hashable, msg: Message) -> list[Outgoing]:
            return [Outgoing(-1, Pong(1)), Outgoing(conn, Pong(2))]

    async with serve(server.make_session(Ghost()), "127.0.0.1", 0) as srv:
        port = srv.sockets[0].getsockname()[1]
        async with connect(f"ws://127.0.0.1:{port}") as ws:
            await ws.send(encode(Ping(1)))
            assert decode(await _recv(ws)) == Pong(2)
