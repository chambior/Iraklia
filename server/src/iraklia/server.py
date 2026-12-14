"""Couche réseau : WebSocket + MessagePack. Aucune règle de jeu ici."""

from __future__ import annotations

import argparse
import asyncio
import logging
from collections.abc import Awaitable, Callable
from pathlib import Path

from websockets.asyncio.server import Server, ServerConnection, serve
from websockets.exceptions import ConnectionClosed

from .gamelog import file_recorders, load_resumable
from .hub import Hub
from .lobby import Lobby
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
                    log.warning("message invalide : %s", exc)
                    hub.note(
                        conn_id, "invalid", reason=str(exc), size=len(raw), head=raw[:200].hex()
                    )
                    await ws.send(encode(Error(str(exc))))
                    continue
                for out in replies:
                    await send(out.conn, out.message)  # type: ignore[arg-type]
        except ConnectionClosed:
            pass
        finally:
            connections.pop(conn_id, None)
            for out in hub.disconnect(conn_id):  # les autres joueurs voient qu'il est parti
                await send(out.conn, out.message)  # type: ignore[arg-type]

    return session


async def start(
    host: str = "127.0.0.1", port: int = 39039, game_logs: Path | None = None
) -> Server:
    lobby = Lobby(file_recorders(game_logs)) if game_logs else Lobby()
    if game_logs and game_logs.is_dir():
        try:
            resumed = lobby.restore(load_resumable(game_logs))
            log.info("salons repris depuis les journaux : %d", resumed)
        except Exception:  # la reprise des parties ne doit jamais empêcher le serveur de démarrer
            log.exception("reprise des parties impossible : le serveur démarre sans elles")
    return await serve(make_session(Hub(lobby)), host, port)


async def _main(host: str, port: int, game_logs: Path | None) -> None:
    logging.basicConfig(
        level=logging.INFO, format="%(asctime)s %(levelname)s %(name)s : %(message)s"
    )
    server = await start(host, port, game_logs)
    log.info("écoute sur %s", [s.getsockname() for s in server.sockets])
    await server.serve_forever()


def main() -> None:
    parser = argparse.ArgumentParser(description="Serveur Iraklia (WebSocket + MessagePack)")
    parser.add_argument("--host", default="127.0.0.1", help="adresse d'écoute (0.0.0.0 : réseau)")
    parser.add_argument("--port", type=int, default=39039)
    parser.add_argument(
        "--game-logs", type=Path, default=Path("logs/games"), help="dossier des parties (JSONL)"
    )
    parser.add_argument(
        "--no-game-logs", action="store_true", help="ne pas enregistrer les parties"
    )
    args = parser.parse_args()
    asyncio.run(_main(args.host, args.port, None if args.no_game_logs else args.game_logs))


if __name__ == "__main__":  # pragma: no cover
    main()
