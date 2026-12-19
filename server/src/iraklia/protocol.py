"""Client/server protocol: versioned MessagePack envelopes.

Each message is a map `{"v": 1, "type": str, ...fields}`. See docs/protocol.md.
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Any

import msgpack

PROTOCOL_VERSION = 1


class ProtocolError(Exception):
    """Malformed message or unsupported version."""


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
    """Client -> server: asks for the map for this number of players."""

    players: int


@dataclass(frozen=True)
class BoardMessage:
    """Server -> client: map (JSON format from docs/board.md) in the `board` field."""

    board: dict[str, Any]


@dataclass(frozen=True)
class Join:
    """Client -> server: join (or create) a lobby, or take back one's seat with `token`."""

    room: str
    name: str = ""
    players: int = 5
    token: str | None = None
    # Requested rules if this message creates the lobby (ignored otherwise); see docs/rules.md §8.
    rules: dict[str, Any] | None = None


@dataclass(frozen=True)
class Joined:
    """Server -> client: assigned seat (`seat` = player number) and reconnection token."""

    room: str
    seat: int
    token: str
    seats: tuple[str | None, ...]
    started: bool
    rules: dict[str, Any] | None = None  # lobby rules (complete)


@dataclass(frozen=True)
class LobbyMessage:
    """Server -> lobby: names of the seated players (None = free seat) and lobby rules."""

    room: str
    seats: tuple[str | None, ...]
    started: bool
    rules: dict[str, Any] | None = None
    # Who is connected, per seat (1.0.5); None: unknown (older server). Sent to the whole lobby
    # on every arrival, reconnection or disconnection.
    online: tuple[bool, ...] | None = None
    # Colour chosen per seat (1.0.9): ("#rrggbb", piece backdrop "dark" or "light"),
    # or None for the seat's default colour. None for the whole field: older server.
    colors: tuple[tuple[str, str] | None, ...] | None = None


@dataclass(frozen=True)
class SetColor:
    """Client -> server (1.0.9): the player's colour ("#rrggbb") and their pieces' backdrop
    ("dark" or "light"). An empty colour reverts to the seat's colour."""

    color: str
    backdrop: str = "dark"


@dataclass(frozen=True)
class ActionMessage:
    """Client -> server: a game action (map `{"_": ...}`, see docs/protocol.md)."""

    action: dict[str, Any]


@dataclass(frozen=True)
class Undo:
    """Client -> server: undoes the player's last move with the current god (`all`: all of them,
    `Recommencer le tour`, "restart the turn"). See docs/annulation.md."""

    all: bool = False


@dataclass(frozen=True)
class GetState:
    """Client -> server: asks again for the current state (after a reconnection)."""


@dataclass(frozen=True)
class Update:
    """Server -> client: events that just happened and the state as seen by this player."""

    events: tuple[dict[str, Any], ...]
    state: dict[str, Any]


Message = (
    Ping
    | Pong
    | Error
    | GetBoard
    | BoardMessage
    | Join
    | Joined
    | LobbyMessage
    | ActionMessage
    | Undo
    | GetState
    | Update
    | SetColor
)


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
        case Join(room, name, players, token, rules):
            body = {"type": "join", "room": room, "name": name, "players": players}
            if token is not None:
                body["token"] = token
            if rules is not None:
                body["rules"] = rules
        case Joined(room, seat, token, seats, started, rules):
            body = {
                "type": "joined",
                "room": room,
                "seat": seat,
                "token": token,
                "seats": list(seats),
                "started": started,
            }
            if rules is not None:
                body["rules"] = rules
        case LobbyMessage(room, seats, started, rules, online, colors):
            body = {"type": "lobby", "room": room, "seats": list(seats), "started": started}
            if rules is not None:
                body["rules"] = rules
            if online is not None:
                body["online"] = list(online)
            if colors is not None:
                body["colors"] = [list(c) if c is not None else None for c in colors]
        case SetColor(color, backdrop):
            body = {"type": "set_color", "color": color, "backdrop": backdrop}
        case ActionMessage(action):
            body = {"type": "action", "action": action}
        case Undo(all_steps):
            body = {"type": "undo", "all": all_steps}
        case GetState():
            body = {"type": "get_state"}
        case Update(events, state):  # pragma: no branch  (exhaustive message union)
            body = {"type": "update", "events": list(events), "state": state}
    return msgpack.packb({"v": PROTOCOL_VERSION, **body})  # type: ignore[no-any-return]


def _int(data: dict[str, Any], key: str) -> int:
    value = data.get(key)
    if not isinstance(value, int) or isinstance(value, bool):
        raise ProtocolError(f"champ '{key}' entier attendu")
    return value


def _str(data: dict[str, Any], key: str, default: str | None = None) -> str:
    value = data.get(key, default)
    if not isinstance(value, str):
        raise ProtocolError(f"champ '{key}' chaîne attendue")
    return value


def _map(data: dict[str, Any], key: str) -> dict[str, Any]:
    value = data.get(key)
    if not isinstance(value, dict) or not all(isinstance(k, str) for k in value):
        raise ProtocolError(f"champ '{key}' map attendue")
    return value


def _optional_map(data: dict[str, Any], key: str) -> dict[str, Any] | None:
    return _map(data, key) if key in data else None


def _seats(data: dict[str, Any]) -> tuple[str | None, ...]:
    seats = data.get("seats")
    if not isinstance(seats, list) or not all(s is None or isinstance(s, str) for s in seats):
        raise ProtocolError("champ 'seats' liste de noms attendue")
    return tuple(seats)


def _online(data: dict[str, Any]) -> tuple[bool, ...] | None:
    if "online" not in data:
        return None
    online = data["online"]
    if not isinstance(online, list) or not all(isinstance(o, bool) for o in online):
        raise ProtocolError("champ 'online' liste de booléens attendue")
    return tuple(online)


def _colors(data: dict[str, Any]) -> tuple[tuple[str, str] | None, ...] | None:
    if "colors" not in data:
        return None
    colors = data["colors"]
    ok = isinstance(colors, list) and all(
        c is None or (isinstance(c, list) and len(c) == 2 and all(isinstance(x, str) for x in c))
        for c in colors
    )
    if not ok:
        raise ProtocolError("champ 'colors' liste de [couleur, fond] attendue")
    return tuple((c[0], c[1]) if c is not None else None for c in colors)


def _bool(data: dict[str, Any], key: str) -> bool:
    value = data.get(key)
    if not isinstance(value, bool):
        raise ProtocolError(f"champ '{key}' booléen attendu")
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
        case "join":
            token = data.get("token")
            if token is not None and not isinstance(token, str):
                raise ProtocolError("champ 'token' chaîne attendue")
            players = _int(data, "players") if "players" in data else 5
            return Join(
                _str(data, "room"),
                _str(data, "name", ""),
                players,
                token,
                _optional_map(data, "rules"),
            )
        case "joined":
            return Joined(
                _str(data, "room"),
                _int(data, "seat"),
                _str(data, "token"),
                _seats(data),
                _bool(data, "started"),
                _optional_map(data, "rules"),
            )
        case "lobby":
            return LobbyMessage(
                _str(data, "room"),
                _seats(data),
                _bool(data, "started"),
                _optional_map(data, "rules"),
                _online(data),
                _colors(data),
            )
        case "set_color":
            return SetColor(_str(data, "color"), _str(data, "backdrop", "dark"))
        case "action":
            return ActionMessage(_map(data, "action"))
        case "undo":
            return Undo(_bool(data, "all") if "all" in data else False)
        case "get_state":
            return GetState()
        case "update":
            events = data.get("events")
            if not isinstance(events, list) or not all(isinstance(e, dict) for e in events):
                raise ProtocolError("champ 'events' liste de maps attendue")
            return Update(tuple(events), _map(data, "state"))
        case other:
            raise ProtocolError(f"type inconnu : {other!r}")
