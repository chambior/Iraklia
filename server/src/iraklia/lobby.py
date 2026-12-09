"""Salons de jeu : sièges, démarrage, application des actions. Logique pure, sans réseau.

Un salon a un nombre de places fixe (celui d'une carte disponible). Chaque joueur reçoit un jeton de
siège pour se reconnecter ; la vraie authentification viendra s'y brancher (voir docs/protocol.md).
La partie démarre quand toutes les places sont prises.
"""

from __future__ import annotations

import random
import re
import secrets
from dataclasses import dataclass

from .board import available_maps, load_map
from .engine import Action, IllegalAction, apply, new_game
from .events import Event
from .state import GameState

_ROOM_ID = re.compile(r"^[A-Za-z0-9_-]{1,32}$")
MAX_NAME = 24


class LobbyError(Exception):
    """Demande refusée (salon plein, jeton invalide, action d'un autre joueur...)."""


@dataclass
class Seat:
    name: str
    token: str


class Room:
    def __init__(self, room_id: str, players: int, rng: random.Random | None = None) -> None:
        if not _ROOM_ID.match(room_id):
            raise LobbyError("nom de salon invalide (1 à 32 caractères : lettres, chiffres, - _)")
        if players not in available_maps():
            raise LobbyError(f"pas de carte pour {players} joueurs")
        self.id = room_id
        self.players = players
        self.seats: list[Seat | None] = [None] * players
        self.state: GameState | None = None
        self._rng = rng or random.Random(secrets.randbits(64))

    @property
    def started(self) -> bool:
        return self.state is not None

    def names(self) -> list[str | None]:
        return [s.name if s else None for s in self.seats]

    def join(self, name: str, token: str | None = None) -> tuple[int, str]:
        """Prend une place (ou reprend la sienne avec son jeton). Renvoie (joueur 1..N, jeton)."""
        if token is not None:
            for index, seat in enumerate(self.seats):
                if seat is not None and secrets.compare_digest(seat.token, token):
                    return index + 1, seat.token
            raise LobbyError("jeton inconnu pour ce salon")
        name = name.strip()
        if not 1 <= len(name) <= MAX_NAME:
            raise LobbyError(f"le nom doit faire 1 à {MAX_NAME} caractères")
        if self.started:
            raise LobbyError("la partie a déjà commencé")
        if any(s is not None and s.name == name for s in self.seats):
            raise LobbyError("ce nom est déjà pris dans le salon")
        for index, seat in enumerate(self.seats):
            if seat is None:
                fresh = Seat(name, secrets.token_hex(16))
                self.seats[index] = fresh
                return index + 1, fresh.token
        raise LobbyError("salon complet")

    @property
    def full(self) -> bool:
        return all(s is not None for s in self.seats)

    def start(self) -> list[Event]:
        if self.started:
            raise LobbyError("la partie a déjà commencé")
        if not self.full:
            raise LobbyError("il manque des joueurs")
        self.state, events = new_game(load_map(self.players), self._rng)
        return events

    def act(self, player: int, action: Action) -> list[Event]:
        """Applique l'action de `player` ; l'action doit porter son propre numéro de joueur."""
        if self.state is None:
            raise LobbyError("la partie n'a pas commencé")
        if action.player != player:
            raise LobbyError("cette action ne vous appartient pas")
        try:
            self.state, events = apply(self.state, action, self._rng)
        except IllegalAction as exc:
            raise LobbyError(f"action refusée : {exc}") from exc
        return events


class Lobby:
    """Registre de salons."""

    MAX_ROOMS = 200

    def __init__(self) -> None:
        self.rooms: dict[str, Room] = {}

    def room(self, room_id: str, players: int) -> Room:
        """Le salon existant, ou un nouveau salon de `players` places."""
        existing = self.rooms.get(room_id)
        if existing is not None:
            return existing
        if len(self.rooms) >= self.MAX_ROOMS:
            raise LobbyError("trop de salons ouverts")
        created = Room(room_id, players)
        self.rooms[room_id] = created
        return created
