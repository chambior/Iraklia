from websockets.asyncio.client import ClientConnection, connect

from iraklia import server
from iraklia.board import Board
from iraklia.protocol import BoardMessage, Error, GetBoard, Ping, Pong, decode, encode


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
            await ws.send(encode(GetBoard(2)))
            assert isinstance(decode(await _recv(ws)), Error)
    finally:
        srv.close()
        await srv.wait_closed()
