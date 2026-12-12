"""Salons de jeu : sièges, démarrage, application des actions. Logique pure, sans réseau.

Un salon a un nombre de places fixe (celui d'une carte disponible). Chaque joueur reçoit un jeton de
siège pour se reconnecter ; la vraie authentification viendra s'y brancher (voir docs/protocol.md).
La partie démarre quand toutes les places sont prises.
"""

from __future__ import annotations

import json
import logging
import re
import secrets
import time
from collections.abc import Callable
from dataclasses import dataclass
from typing import Any

from ._core import core, load_board
from .board import available_maps

log = logging.getLogger("iraklia.lobby")

_ROOM_ID = re.compile(r"^[A-Za-z0-9_-]{1,32}$")
MAX_NAME = 24

# Un salon sans activité depuis ce délai n'est ni repris au redémarrage ni gardé quand la place
# manque : jamais démarré, 24 h ; partie commencée (abandonnée en route), 72 h.
IDLE_HOURS_WAITING = 24.0
IDLE_HOURS_STARTED = 72.0

# Règles des journaux d'avant la 1.0.3, qui ne les notent pas : celles des versions 1.0.1 et 1.0.2.
LEGACY_RULES: dict[str, Any] = {"version": "1.0.2"}

# Enregistreur de partie : reçoit un dict JSON par ligne (voir docs/game-logs.md).
Recorder = Callable[[dict[str, Any]], None]


class LobbyError(Exception):
    """Demande refusée (salon plein, jeton invalide, action d'un autre joueur...)."""


@dataclass
class Seat:
    name: str
    token: str


class Room:
    def __init__(
        self,
        room_id: str,
        players: int,
        seed: int | None = None,
        recorder: Recorder | None = None,
        rules: dict[str, Any] | None = None,
    ) -> None:
        if not _ROOM_ID.match(room_id):
            raise LobbyError("nom de salon invalide (1 à 32 caractères : lettres, chiffres, - _)")
        if players not in available_maps():
            raise LobbyError(f"pas de carte pour {players} joueurs")
        self.id = room_id
        self.players = players
        self.rules = normalize_rules(rules)
        self.seats: list[Seat | None] = [None] * players
        self.game: core.State | None = None
        # La graine suffit à rejouer la partie à l'identique : mêmes dés, même pioche.
        self.seed = secrets.randbits(64) if seed is None else seed
        self._recorder = recorder
        self._seq = 0
        self.last_active = time.time()  # dernière ligne de journal (arrivée, coup, connexion…)

    @property
    def started(self) -> bool:
        return self.game is not None

    @property
    def finished(self) -> bool:
        return self.game is not None and self.game.phase == "finished"

    def idle(self, now: float | None = None) -> bool:
        """Terminé, ou sans activité depuis plus longtemps que sa limite (voir IDLE_HOURS_*)."""
        hours = IDLE_HOURS_STARTED if self.started else IDLE_HOURS_WAITING
        return self.finished or (now or time.time()) - self.last_active > hours * 3600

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
        for index, seat in enumerate(self.seats):  # pragma: no branch  (complet => démarrée)
            if seat is None:
                fresh = Seat(name, secrets.token_hex(16))
                self.seats[index] = fresh
                # Le jeton est écrit dans le journal : il permet de reprendre la partie après un
                # redémarrage du serveur (voir `restore`). Le journal reste donc privé.
                self._record(
                    "join",
                    players=self.players,
                    rules=self.rules,
                    seat=index + 1,
                    name=name,
                    token=fresh.token,
                )
                return index + 1, fresh.token
        raise LobbyError("salon complet")  # pragma: no cover  (défensif)

    @property
    def full(self) -> bool:
        return all(s is not None for s in self.seats)

    def start(self) -> list[dict[str, Any]]:
        if self.started:
            raise LobbyError("la partie a déjà commencé")
        if not self.full:
            raise LobbyError("il manque des joueurs")
        self.game, raw = core.start_game(
            load_board(self.players), self.seed, json.dumps(self.rules)
        )
        events: list[dict[str, Any]] = json.loads(raw)
        self._record(
            "start",
            players=self.players,
            rules=self.rules,
            names=self.names(),
            bots=[bool(n and n.startswith("robot")) for n in self.names()],
            seed=self.seed,
            rng="pcg32",
            events=events,
        )
        return events

    def view(self, seat: int) -> dict[str, Any]:
        """L'état tel que le joueur `seat` peut le voir (voir docs/protocol.md)."""
        assert self.game is not None
        view: dict[str, Any] = json.loads(self.game.view(seat))
        return view

    def act(self, player: int, action: dict[str, Any]) -> list[dict[str, Any]]:
        """Applique l'action de `player` ; l'action doit porter son propre numéro de joueur."""
        if self.game is None:
            raise LobbyError("la partie n'a pas commencé")
        if action.get("player") != player:
            self._record(
                "rejected",
                player=player,
                action=_loggable(action),
                reason="pas son numéro de joueur",
            )
            raise LobbyError("cette action ne vous appartient pas")
        try:
            text = json.dumps(action)
        except (TypeError, ValueError) as exc:
            self._record("rejected", player=player, action=repr(action), reason=str(exc))
            raise LobbyError(f"action illisible : {exc}") from exc
        try:
            events: list[dict[str, Any]] = json.loads(self.game.apply(text))
        except core.IllegalAction as exc:  # le cœur ne consomme aucun dé quand il refuse
            self._record("rejected", player=player, action=action, reason=str(exc))
            raise LobbyError(f"action refusée : {exc}") from exc
        except ValueError as exc:  # action mal formée
            self._record("rejected", player=player, action=action, reason=f"mal formée : {exc}")
            raise LobbyError(f"action invalide : {exc}") from exc
        self._record("action", player=player, action=action, events=events)
        return events

    def note(self, kind: str, **fields: Any) -> None:
        """Ajoute une ligne au journal (connexions, messages invalides) : sans effet sur le jeu."""
        self._record(kind, **fields)

    @classmethod
    def restore(cls, entries: list[dict[str, Any]], recorder: Recorder | None) -> Room | None:
        """Reconstruit un salon depuis son journal : sièges, jetons, et la partie rejouée.

        Renvoie None si le journal ne se rejoue pas (ancien moteur, journal sans joueurs)."""
        joins = [e for e in entries if e.get("kind") == "join"]
        start = next((e for e in entries if e.get("kind") == "start"), None)
        if start is not None:
            players, seed = int(start["players"]), int(start["seed"])
            if start.get("rng") != "pcg32":
                return None
        elif joins:
            players, seed = int(joins[0]["players"]), None
        else:
            return None
        if start is not None and len({int(e["seat"]) for e in joins}) < players:
            return None  # journal d'avant les jetons : les joueurs n'ont plus de siège à reprendre
        # Les règles notées au départ (ou à la première arrivée) ; un journal d'avant la 1.0.3 n'en
        # a pas : ce sont alors celles de la 1.0.2, pour rejouer la partie à l'identique.
        noted = start if start is not None else joins[0]
        rules = noted.get("rules", LEGACY_RULES)
        room = cls(str(entries[0]["room"]), players, seed=seed, rules=rules)
        for e in joins:
            room.seats[int(e["seat"]) - 1] = Seat(str(e["name"]), str(e["token"]))
        if start is not None:
            game, raw = core.start_game(load_board(players), room.seed, json.dumps(room.rules))
            # La mise en place aussi doit se rejouer à l'identique (îles, dieux, créatures tirés).
            if "events" in start and json.loads(raw) != start["events"]:
                log.warning(
                    "journal non repris : %s (la mise en place ne redonne pas les mêmes "
                    "événements, moteur changé ?)",
                    entries[0].get("room"),
                )
                return None
            for e in entries:
                if e.get("kind") == "action":
                    events = json.loads(game.apply(json.dumps(e["action"])))
                    # Un moteur dont les règles ont changé peut accepter le coup mais en tirer
                    # autre chose : on ne reprend pas une partie qui ne se rejoue pas à l'identique.
                    if "events" in e and events != e["events"]:
                        log.warning(
                            "journal non repris : %s (le coup n° %s ne redonne pas les mêmes "
                            "événements, moteur changé ?)",
                            entries[0].get("room"),
                            e.get("seq"),
                        )
                        return None
            room.game = game
        room._seq = max((int(e.get("seq", 0)) for e in entries), default=0)
        room._recorder = recorder
        room.last_active = _timestamp(entries[-1])
        return room

    def _record(self, kind: str, **fields: Any) -> None:
        self.last_active = time.time()
        if self._recorder is None:
            return
        self._seq += 1
        self._recorder(
            {"seq": self._seq, "t": round(time.time(), 3), "room": self.id, "kind": kind, **fields}
        )


class Lobby:
    """Registre de salons."""

    MAX_ROOMS = 200

    def __init__(self, recorder_for: Callable[[str], Recorder] | None = None) -> None:
        self.rooms: dict[str, Room] = {}
        self._recorder_for = recorder_for
        # Salons où quelqu'un est connecté (fourni par le hub) : jamais oubliés par purge().
        self.in_use: Callable[[Room], bool] = lambda room: False

    def restore(self, resumable: list[tuple[list[dict[str, Any]], Recorder]]) -> int:
        """Remet en place les salons d'avant un redémarrage ; renvoie combien ont été repris.

        Au plus MAX_ROOMS salons, les plus récemment actifs d'abord : des journaux en trop ne
        doivent pas empêcher d'ouvrir de nouveaux salons."""
        count = 0
        resumable = sorted(
            resumable, key=lambda r: _timestamp(r[0][-1]) if r[0] else 0.0, reverse=True
        )
        if len(resumable) > self.MAX_ROOMS:
            log.warning("%d journaux en trop ignorés (MAX_ROOMS)", len(resumable) - self.MAX_ROOMS)
            resumable = resumable[: self.MAX_ROOMS]
        for entries, recorder in resumable:
            try:
                room = Room.restore(entries, recorder)
            except Exception:  # un journal abîmé ne doit pas empêcher le serveur de démarrer
                log.exception("journal non repris : %s", entries[0].get("room") if entries else "?")
                continue
            if room is not None:
                self.rooms[room.id] = room
                count += 1
        return count

    def purge(self, now: float | None = None) -> int:
        """Oublie les salons terminés ou inactifs (voir Room.idle) ; renvoie combien."""
        stale = [rid for rid, r in self.rooms.items() if r.idle(now) and not self.in_use(r)]
        for rid in stale:
            del self.rooms[rid]
        if stale:
            log.info("salons oubliés (terminés ou inactifs) : %d", len(stale))
        return len(stale)

    def room(self, room_id: str, players: int, rules: dict[str, Any] | None = None) -> Room:
        """Le salon existant (ses règles restent les siennes), ou un nouveau salon de `players`
        places avec ces règles (les règles officielles si aucune n'est donnée)."""
        existing = self.rooms.get(room_id)
        if existing is not None:
            return existing
        if len(self.rooms) >= self.MAX_ROOMS:
            self.purge()
        if len(self.rooms) >= self.MAX_ROOMS:
            raise LobbyError("trop de salons ouverts")
        created = Room(
            room_id,
            players,
            recorder=self._recorder_for(room_id) if self._recorder_for else None,
            rules=rules,
        )
        self.rooms[room_id] = created
        return created


def normalize_rules(rules: Any) -> dict[str, Any]:
    """Règles complètes, vérifiées par le cœur (champs manquants : règles officielles)."""
    if rules is None:
        rules = {}
    if not isinstance(rules, dict):
        raise LobbyError("règles invalides : objet attendu")
    try:
        complete: dict[str, Any] = json.loads(core.rules(json.dumps(rules)))
    except (TypeError, ValueError) as exc:
        raise LobbyError(f"règles invalides : {exc}") from exc
    return complete


def _timestamp(entry: dict[str, Any]) -> float:
    """Heure d'une ligne de journal (0 si absente ou illisible)."""
    try:
        return float(entry.get("t", 0))
    except (TypeError, ValueError):
        return 0.0


def _loggable(value: Any) -> Any:
    """La valeur telle quelle si elle s'écrit en JSON, sinon sa représentation (octets…)."""
    try:
        json.dumps(value)
    except (TypeError, ValueError):
        return repr(value)
    return value
