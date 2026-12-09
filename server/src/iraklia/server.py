"""Couche réseau : WebSocket + MessagePack. Aucune règle de jeu ici."""

from __future__ import annotations

import asyncio
import logging

from websockets.asyncio.server import Server, ServerConnection, serve
from websockets.exceptions import ConnectionClosed

from .board import MapError, load_map_dict
from .protocol import (
    BoardMessage,
    Error,
    GetBoard,
    Message,
    Ping,
    Pong,
    ProtocolError,
    decode,
    encode,
)

log = logging.getLogger("iraklia")


def handle(msg: Message) -> Message | None:
    """Réponse à un message client (fonction pure, facile à tester)."""
    match msg:
        case Ping(seq):
            return Pong(seq)
        case GetBoard(players):
            try:
                return BoardMessage(load_map_dict(players))
            except MapError as exc:
                return Error(str(exc))
        case _:
            return Error("message inattendu côté serveur")


async def _session(ws: ServerConnection) -> None:
    try:
        async for raw in ws:
            if isinstance(raw, str):
                await ws.send(encode(Error("binaire attendu")))
                continue
            try:
                reply = handle(decode(raw))
            except ProtocolError as exc:
                reply = Error(str(exc))
            if reply is not None:
                await ws.send(encode(reply))
    except ConnectionClosed:
        pass


async def start(host: str = "127.0.0.1", port: int = 39039) -> Server:
    return await serve(_session, host, port)


async def _main() -> None:
    logging.basicConfig(level=logging.INFO)
    server = await start()
    log.info("écoute sur %s", [s.getsockname() for s in server.sockets])
    await server.serve_forever()


if __name__ == "__main__":
    asyncio.run(_main())
