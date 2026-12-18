"""Le « hub » relie connexions et salons. Pur : reçoit un message, renvoie des messages à envoyer.

Aucune E/S ici (voir server.py) : on peut donc le tester sans ouvrir de socket.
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
        """La place reste réservée : le joueur reviendra avec son jeton. Les autres joueurs du salon
        reçoivent la liste à jour de qui est connecté."""
        session = self._sessions.pop(conn, None)
        if session is None:
            return []
        session.room.note("disconnect", seat=session.seat)
        lobby = self._lobby(session.room)
        return [Outgoing(c, lobby) for c in self._members(session.room)]

    def note(self, conn: Hashable, kind: str, **fields: object) -> None:
        """Journalise un événement de connexion dans le salon du joueur (s'il en a un)."""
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
            return [Outgoing(conn, Error(str(exc)))]

    def _handle(self, conn: Hashable, msg: Message) -> list[Outgoing]:
        match msg:
            case Ping(seq):
                return [Outgoing(conn, Pong(seq))]
            case GetBoard(players):
                try:
                    return [Outgoing(conn, BoardMessage(load_map_dict(players)))]
                except MapError as exc:
                    return [Outgoing(conn, Error(str(exc)))]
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
                lobby = self._lobby(session.room)  # tout le salon voit la nouvelle couleur
                return [Outgoing(c, lobby) for c in self._members(session.room)]
            case GetState():
                session = self._session(conn)
                if not session.room.started:
                    raise LobbyError("la partie n'a pas commencé")
                return [Outgoing(conn, self._update(session.room, session.seat, []))]
            case _:
                return [Outgoing(conn, Error("message inattendu côté serveur"))]

    def _session(self, conn: Hashable) -> _Session:
        session = self._sessions.get(conn)
        if session is None:
            raise LobbyError("rejoignez d'abord un salon (join)")
        return session

    def _join(self, conn: Hashable, msg: Join) -> list[Outgoing]:
        if conn in self._sessions:
            raise LobbyError("déjà dans un salon")
        room = self.lobby.room(msg.room, msg.players, msg.rules)
        seat, token = room.join(msg.name, msg.token)
        for other in [c for c, s in self._sessions.items() if s.room is room and s.seat == seat]:
            del self._sessions[other]  # une seule connexion par siège : la plus récente
        self._sessions[conn] = _Session(room, seat)
        room.note("connect", seat=seat, reconnect=msg.token is not None)
        out = [
            Outgoing(
                conn, Joined(room.id, seat, token, tuple(room.names()), room.started, room.rules)
            )
        ]
        if msg.token is not None and room.started:
            out.append(Outgoing(conn, self._update(room, seat, [])))
            # tout le salon (le revenant compris) apprend qu'il est de nouveau là
            lobby = self._lobby(room)
            return out + [Outgoing(c, lobby) for c in self._members(room)]
        events: list[dict[str, object]] = []
        if room.full and not room.started:
            events = room.start()
        lobby = self._lobby(room)
        out += [Outgoing(c, lobby) for c in self._members(room) if c != conn]
        out.append(Outgoing(conn, lobby))  # l'arrivant apprend qui est connecté
        if room.started:
            out += self._broadcast(room, events)
        return out

    def _lobby(self, room: Room) -> LobbyMessage:
        """Qui est assis, et qui est connecté en ce moment (une session par siège au plus)."""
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
