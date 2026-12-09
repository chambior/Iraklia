"""Protocole client/serveur : enveloppes MessagePack versionnées.

Chaque message est une map `{"v": 1, "type": str, ...champs}`. Voir docs/protocol.md.
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Any

import msgpack

PROTOCOL_VERSION = 1


class ProtocolError(Exception):
    """Message mal formé ou version non supportée."""


@dataclass(frozen=True)
class Ping:
    seq: int


@dataclass(frozen=True)
class Pong:
    seq: int


@dataclass(frozen=True)
class Error:
    reason: str


@dataclass(frozen=True)
class GetBoard:
    """Client -> serveur : demande la carte pour ce nombre de joueurs."""

    players: int


@dataclass(frozen=True)
class BoardMessage:
    """Serveur -> client : carte (format JSON de docs/board.md) dans le champ `board`."""

    board: dict[str, Any]


Message = Ping | Pong | Error | GetBoard | BoardMessage


def encode(msg: Message) -> bytes:
    match msg:
        case Ping(seq):
            body: dict[str, Any] = {"type": "ping", "seq": seq}
        case Pong(seq):
            body = {"type": "pong", "seq": seq}
        case Error(reason):
            body = {"type": "error", "reason": reason}
        case GetBoard(players):
            body = {"type": "get_board", "players": players}
        case BoardMessage(board):
            body = {"type": "board", "board": board}
    return msgpack.packb({"v": PROTOCOL_VERSION, **body})  # type: ignore[no-any-return]


def _int(data: dict[str, Any], key: str) -> int:
    value = data.get(key)
    if not isinstance(value, int) or isinstance(value, bool):
        raise ProtocolError(f"champ '{key}' entier attendu")
    return value


def decode(raw: bytes) -> Message:
    try:
        data = msgpack.unpackb(raw, raw=False)
    except Exception as exc:
        raise ProtocolError("MessagePack invalide") from exc
    if not isinstance(data, dict):
        raise ProtocolError("map attendue")
    if data.get("v") != PROTOCOL_VERSION:
        raise ProtocolError(f"version non supportée : {data.get('v')!r}")
    match data.get("type"):
        case "ping":
            return Ping(_int(data, "seq"))
        case "pong":
            return Pong(_int(data, "seq"))
        case "error":
            return Error(str(data.get("reason", "")))
        case "get_board":
            return GetBoard(_int(data, "players"))
        case "board":
            board = data.get("board")
            if not isinstance(board, dict):
                raise ProtocolError("champ 'board' map attendue")
            return BoardMessage(board)
        case other:
            raise ProtocolError(f"type inconnu : {other!r}")
