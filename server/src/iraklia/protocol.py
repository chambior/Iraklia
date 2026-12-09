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


Message = Ping | Pong | Error


def encode(msg: Message) -> bytes:
    match msg:
        case Ping(seq):
            body: dict[str, Any] = {"type": "ping", "seq": seq}
        case Pong(seq):
            body = {"type": "pong", "seq": seq}
        case Error(reason):
            body = {"type": "error", "reason": reason}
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
        case other:
            raise ProtocolError(f"type inconnu : {other!r}")
