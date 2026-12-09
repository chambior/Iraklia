"""Couche réseau : WebSocket + MessagePack. Aucune règle de jeu ici."""

from __future__ import annotations

import asyncio
import logging
from collections.abc import Awaitable, Callable

from websockets.asyncio.server import Server, ServerConnection, serve
from websockets.exceptions import ConnectionClosed

from .hub import Hub
from .protocol import Error, Message, ProtocolError, decode, encode

log = logging.getLogger("iraklia")


def make_session(hub: Hub) -> Callable[[ServerConnection], Awaitable[None]]:
    """Gestionnaire de connexion : un seul `Hub` partagé par toutes les connexions."""
    connections: dict[int, ServerConnection] = {}

    async def send(conn_id: int, message: Message) -> None:
        ws = connections.get(conn_id)
        if ws is not None:
            try:
                await ws.send(encode(message))
            except ConnectionClosed:
                pass

    async def session(ws: ServerConnection) -> None:
        conn_id = id(ws)
        connections[conn_id] = ws
        try:
            async for raw in ws:
                if isinstance(raw, str):
                    await ws.send(encode(Error("binaire attendu")))
                    continue
                try:
                    replies = hub.handle(conn_id, decode(raw))
                except ProtocolError as exc:
                    await ws.send(encode(Error(str(exc))))
                    continue
                for out in replies:
                    await send(out.conn, out.message)  # type: ignore[arg-type]
        except ConnectionClosed:
            pass
        finally:
            connections.pop(conn_id, None)
            hub.disconnect(conn_id)

    return session


async def start(host: str = "127.0.0.1", port: int = 39039) -> Server:
    return await serve(make_session(Hub()), host, port)


async def _main() -> None:
    logging.basicConfig(level=logging.INFO)
    server = await start()
    log.info("écoute sur %s", [s.getsockname() for s in server.sockets])
    await server.serve_forever()


if __name__ == "__main__":
    asyncio.run(_main())
