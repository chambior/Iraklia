"""The "hub" ties connections to lobbies. Pure: takes a message, returns messages to send.

No I/O here (see server.py), so it can be tested without opening a socket.
"""

from __future__ import annotations

import logging
from collections.abc import Hashable
from dataclasses import dataclass

from .board import MapError, load_map_dict
from .lobby import Lobby, LobbyError, Room
from .protocol import (
    ActionMessage,
    BoardMessage,
    Error,
    GetBoard,
    GetState,
    Join,
    Joined,
    LobbyMessage,
    Message,
    Ping,
    Pong,
    SetColor,
    Undo,
    Update,
)

log = logging.getLogger("iraklia.hub")


@dataclass(frozen=True)
class Outgoing:
    conn: Hashable
    message: Message


@dataclass
class _Session:
    room: Room
    seat: int


class Hub:
    def __init__(self, lobby: Lobby | None = None) -> None:
        self.lobby = lobby or Lobby()
        self.lobby.in_use = lambda room: any(s.room is room for s in self._sessions.values())
        self._sessions: dict[Hashable, _Session] = {}

    def disconnect(self, conn: Hashable) -> list[Outgoing]:
        """The seat stays reserved: the player will come back with their token. The other players in
        the lobby get the updated list of who is connected."""
        session = self._sessions.pop(conn, None)
        if session is None:
            return []
        session.room.note("disconnect", seat=session.seat)
        lobby = self._lobby(session.room)
        return [Outgoing(c, lobby) for c in self._members(session.room)]

    def note(self, conn: Hashable, kind: str, **fields: object) -> None:
        """Logs a connection event in the player's lobby (if they have one)."""
        session = self._sessions.get(conn)
        if session is not None:
            session.room.note(kind, seat=session.seat, **fields)

    def handle(self, conn: Hashable, msg: Message) -> list[Outgoing]:
        try:
            return self._handle(conn, msg)
        except LobbyError as exc:
            session = self._sessions.get(conn)
            who = f"joueur {session.seat} ({session.room.id})" if session else "hors salon"
            log.warning("refus pour %s : %s | message : %s", who, exc, _short(msg))
            return [Outgoing(conn, exc.to_message())]

    def _handle(self, conn: Hashable, msg: Message) -> list[Outgoing]:
        match msg:
            case Ping(seq):
                return [Outgoing(conn, Pong(seq))]
            case GetBoard(players):
                try:
                    return [Outgoing(conn, BoardMessage(load_map_dict(players)))]
                except MapError as exc:
                    return [Outgoing(conn, exc.to_message())]
            case Join():
                return self._join(conn, msg)
            case ActionMessage(action):
                session = self._session(conn)
                log.info(
                    "action du joueur %d (%s) : %s", session.seat, session.room.id, _short(msg)
                )
                events = session.room.act(session.seat, action)
                return self._broadcast(session.room, events)
            case Undo(all_steps):
                session = self._session(conn)
                log.info(
                    "annulation du joueur %d (%s)%s",
                    session.seat,
                    session.room.id,
                    " : tout le tour" if all_steps else "",
                )
                events = session.room.undo(session.seat, all_steps)
                return self._broadcast(session.room, events)
            case SetColor(color, backdrop):
                session = self._session(conn)
                session.room.set_color(session.seat, color, backdrop)
                lobby = self._lobby(session.room)  # the whole lobby sees the new colour
                return [Outgoing(c, lobby) for c in self._members(session.room)]
            case GetState():
                session = self._session(conn)
                if not session.room.started:
                    raise LobbyError("la partie n'a pas commencé", "lobby.not_started")
                return [Outgoing(conn, self._update(session.room, session.seat, []))]
            case _:
                return [
                    Outgoing(
                        conn, Error("message inattendu côté serveur", "protocol.unexpected_message")
                    )
                ]

    def _session(self, conn: Hashable) -> _Session:
        session = self._sessions.get(conn)
        if session is None:
            raise LobbyError("rejoignez d'abord un salon (join)", "lobby.join_first")
        return session

    def _join(self, conn: Hashable, msg: Join) -> list[Outgoing]:
        if conn in self._sessions:
            raise LobbyError("déjà dans un salon", "lobby.already_joined")
        room = self.lobby.room(msg.room, msg.players, msg.rules)
        seat, token = room.join(msg.name, msg.token)
        for other in [c for c, s in self._sessions.items() if s.room is room and s.seat == seat]:
            del self._sessions[other]  # one connection per seat: the most recent
        self._sessions[conn] = _Session(room, seat)
        room.note("connect", seat=seat, reconnect=msg.token is not None)
        out = [
            Outgoing(
                conn, Joined(room.id, seat, token, tuple(room.names()), room.started, room.rules)
            )
        ]
        if msg.token is not None and room.started:
            out.append(Outgoing(conn, self._update(room, seat, [])))
            # the whole lobby (the returning player included) learns they are back
            lobby = self._lobby(room)
            return out + [Outgoing(c, lobby) for c in self._members(room)]
        events: list[dict[str, object]] = []
        if room.full and not room.started:
            events = room.start()
        lobby = self._lobby(room)
        out += [Outgoing(c, lobby) for c in self._members(room) if c != conn]
        out.append(Outgoing(conn, lobby))  # the newcomer learns who is connected
        if room.started:
            out += self._broadcast(room, events)
        return out

    def _lobby(self, room: Room) -> LobbyMessage:
        """Who is seated, and who is connected right now (at most one session per seat)."""
        here = {s.seat for s in self._sessions.values() if s.room is room}
        online = tuple(seat in here for seat in range(1, room.players + 1))
        return LobbyMessage(
            room.id, tuple(room.names()), room.started, room.rules, online, room.colors()
        )

    def _members(self, room: Room) -> list[Hashable]:
        return [c for c, s in self._sessions.items() if s.room is room]

    def _update(self, room: Room, seat: int, events: list[dict[str, object]]) -> Update:
        return Update(tuple(events), room.view(seat))

    def _broadcast(self, room: Room, events: list[dict[str, object]]) -> list[Outgoing]:
        return [
            Outgoing(c, self._update(room, s.seat, events))
            for c, s in self._sessions.items()
            if s.room is room
        ]


def _short(msg: object, limit: int = 300) -> str:
    text = repr(msg)
    return text if len(text) <= limit else text[:limit] + "…"
