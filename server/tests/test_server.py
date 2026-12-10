from websockets.asyncio.client import ClientConnection, connect

from iraklia import server
from iraklia.board import Board
from iraklia.protocol import (
    ActionMessage,
    BoardMessage,
    Error,
    GetBoard,
    Join,
    Joined,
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
        # La 5e arrivée démarre la partie : tout le monde reçoit un `update`.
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
