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

# Couleurs des sièges 1 à 5 tant qu'un joueur n'en a pas choisi
# (client/src/board_view.cpp, player_color).
SEAT_COLORS = ("#8a40c8", "#ecc828", "#3c6edc", "#d23737", "#3caa50")
# Distance minimale (RVB) entre la couleur choisie et celle d'un autre joueur :
# on doit les distinguer.
MIN_COLOR_DISTANCE = 90.0
_HEX_COLOR = re.compile(r"#[0-9a-fA-F]{6}")


def _rgb(color: str) -> tuple[int, int, int]:
    return int(color[1:3], 16), int(color[3:5], 16), int(color[5:7], 16)


# Enregistreur de partie : reçoit un dict JSON par ligne (voir docs/game-logs.md).
Recorder = Callable[[dict[str, Any]], None]


class LobbyError(Exception):
    """Demande refusée (salon plein, jeton invalide, action d'un autre joueur...)."""


@dataclass
class Seat:
    name: str
    token: str
    color: str | None = None  # « #rrggbb » choisi par le joueur (1.0.9) ; None : celle du siège
    backdrop: str = "dark"  # fond de ses pions : « dark » ou « light »


@dataclass
class _Saved:
    """Annulation du tour (docs/annulation.md) : l'état d'avant un coup réversible."""

    state: core.State  # copie de la partie juste avant le coup
    action: dict[str, Any]
    seq: int  # ligne du journal où le coup est noté (0 sans journal)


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
        # Annulation du tour : une sauvegarde par coup réversible du dieu en cours, la plus récente
        # en dernier. Vidée à chaque coup irréversible et au dieu suivant ; en mémoire seulement.
        self._undo: list[_Saved] = []
        # Ce qui a fermé l'annulation pendant ce dieu (le « mur ») : "griffin", "dice", "draw"
        # (carte retournée par Zeus), "decision" (un autre joueur a décidé), "resume" (reprise
        # après un redémarrage), ou None (on remonte jusqu'au début du dieu).
        self._undo_after: str | None = None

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

    def colors(self) -> tuple[tuple[str, str] | None, ...]:
        """Couleur choisie par siège (avec le fond de ses pions), None : celle du siège."""
        return tuple(
            (s.color, s.backdrop) if s is not None and s.color is not None else None
            for s in self.seats
        )

    def color_of(self, seat: int) -> str:
        chosen = self.seats[seat - 1]
        if chosen is not None and chosen.color is not None:
            return chosen.color
        return SEAT_COLORS[(seat - 1) % len(SEAT_COLORS)]

    def set_color(self, seat: int, color: str, backdrop: str) -> None:
        """Le joueur `seat` choisit sa couleur (« #rrggbb », vide : celle du siège) et le fond
        de ses pions. Refusée si elle est trop proche de celle d'un autre joueur."""
        if backdrop not in ("dark", "light"):
            raise LobbyError("fond des pions : « dark » ou « light »")
        if color and not _HEX_COLOR.fullmatch(color):
            raise LobbyError("couleur attendue au format #rrggbb")
        seat_obj = self.seats[seat - 1]
        if seat_obj is None:
            raise LobbyError("place libre")
        wanted = color.lower() if color else SEAT_COLORS[(seat - 1) % len(SEAT_COLORS)]
        mine = _rgb(wanted)
        for other in range(1, self.players + 1):  # places libres comprises : leur couleur de siège
            if other == seat:
                continue
            theirs = _rgb(self.color_of(other))
            distance = sum((a - b) ** 2 for a, b in zip(mine, theirs, strict=True)) ** 0.5
            if distance < MIN_COLOR_DISTANCE:
                taken = self.seats[other - 1]
                who = taken.name if taken is not None else f"la place {other} (libre)"
                raise LobbyError(f"couleur trop proche de celle de {who}")
        seat_obj.color = color.lower() if color else None
        seat_obj.backdrop = backdrop
        self._record("color", seat=seat, color=seat_obj.color, backdrop=backdrop)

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
        view["undo"] = len(self._undo)  # coups que le joueur qui agit peut encore annuler
        view["undo_after"] = self._undo_after  # jusqu'où « Revenir » ramène (None : début du dieu)
        return view

    @property
    def undoable(self) -> int:
        """Nombre de coups du dieu en cours qui peuvent encore être annulés."""
        return len(self._undo)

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
        before = self.game.copy()
        try:
            raw, step = self.game.apply_turn(text)
        except core.IllegalAction as exc:  # le cœur ne consomme aucun dé quand il refuse
            self._record("rejected", player=player, action=action, reason=str(exc))
            raise LobbyError(f"action refusée : {exc}") from exc
        except ValueError as exc:  # action mal formée
            self._record("rejected", player=player, action=action, reason=f"mal formée : {exc}")
            raise LobbyError(f"action invalide : {exc}") from exc
        events: list[dict[str, Any]] = json.loads(raw)
        self._record("action", player=player, action=action, events=events)
        self._track_undo(before, action, step, events)
        return with_kraken_path(events, action)

    def _track_undo(
        self,
        before: core.State,
        action: dict[str, Any],
        step: str,
        events: list[dict[str, Any]] | None = None,
    ) -> None:
        """Tient la pile d'annulation à jour après un coup joué (classé par le cœur)."""
        if step == "reversible":
            self._undo.append(_Saved(before, action, self._seq))
            return
        # irréversible, dieu suivant, ou hors d'un tour de dieu : on ne remonte plus avant
        self._undo.clear()
        self._undo_after = _wall(events or []) if step == "irreversible" else None

    def undo(self, player: int, all_steps: bool = False) -> list[dict[str, Any]]:
        """Annule le dernier coup de `player`, ou tous ceux du dieu en cours (`all_steps`, bouton
        « Recommencer le tour »).

        Seul le joueur qui joue son dieu peut annuler, et seulement les coups réversibles joués
        depuis le début du dieu ou depuis le dernier coup irréversible (docs/annulation.md)."""
        if self.game is None:
            raise LobbyError("la partie n'a pas commencé")
        if self.game.phase != "actions" or self.game.current_player != player:
            self._record("rejected", player=player, action={"_": "Undo"}, reason="pas son tour")
            raise LobbyError("vous ne pouvez annuler que pendant votre tour de dieu")
        if not self._undo:
            self._record("rejected", player=player, action={"_": "Undo"}, reason="rien à annuler")
            raise LobbyError("rien à annuler")
        events = self._rewind(player, len(self._undo) if all_steps else 1, all_steps)
        undone = events[0]["actions"]
        self._record(
            "undo",
            player=player,
            all=all_steps,
            undone=undone,
            cycle=self.game.cycle,
            state=json.loads(self.game.snapshot()),
            events=events,
        )
        return events

    def _rewind(self, player: int, count: int, all_steps: bool) -> list[dict[str, Any]]:
        """Reprend l'état d'avant les `count` derniers coups ; renvoie l'événement TurnRewound."""
        assert self.game is not None and 1 <= count <= len(self._undo)
        undone = self._undo[-count:]
        del self._undo[-count:]
        self.game.restore(undone[0].state)  # le hasard continue : il n'est pas sauvegardé
        return [
            {
                "_": "TurnRewound",
                "player": player,
                "all": all_steps,
                "undone": count,
                "remaining": len(self._undo),
                "actions": [{"seq": s.seq, "action": s.action} for s in reversed(undone)],
            }
        ]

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
        for e in entries:  # couleurs choisies (1.0.9), la dernière de chaque siège
            if e.get("kind") == "color" and room.seats[int(e["seat"]) - 1] is not None:
                chosen = room.seats[int(e["seat"]) - 1]
                assert chosen is not None
                chosen.color = e.get("color")
                chosen.backdrop = str(e.get("backdrop", "dark"))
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
            room.game = game
            for e in entries:
                if e.get("kind") == "action":
                    before = game.copy()
                    raw, step = game.apply_turn(json.dumps(e["action"]))
                    events = json.loads(raw)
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
                    room._seq = int(e.get("seq", 0))
                    room._track_undo(before, e["action"], step, events)
                elif e.get("kind") == "undo":
                    # Les coups annulés sont restés dans le journal (le hasard a avancé pendant
                    # eux) : on les a rejoués, on annule maintenant comme pendant la partie.
                    count = len(e.get("undone", []))
                    if not 1 <= count <= len(room._undo):
                        log.warning(
                            "journal non repris : %s (l'annulation n° %s ne correspond à "
                            "aucun coup)",
                            entries[0].get("room"),
                            e.get("seq"),
                        )
                        return None
                    room._rewind(int(e["player"]), count, bool(e.get("all", False)))
                    if "state" in e and json.loads(game.snapshot()) != e["state"]:
                        log.warning(
                            "journal non repris : %s (l'annulation n° %s ne redonne pas le même "
                            "état)",
                            entries[0].get("room"),
                            e.get("seq"),
                        )
                        return None
            room._undo.clear()  # la pile vit en mémoire : vide après une reprise
            if game.phase == "actions":
                room._undo_after = "resume"  # en plein dieu : on ne remontera pas avant la reprise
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


def with_kraken_path(events: list[dict[str, Any]], action: Any) -> list[dict[str, Any]]:
    """Ajoute au `CreatureEffect` du Kraken sa case de plongée et son chemin, tirés de l'action.

    Le cœur ne donne que la case d'arrivée ; le client en a besoin pour montrer le trajet. Ajouté
    seulement aux événements envoyés : le journal garde ceux du cœur, pour rejouer à l'identique.
    """
    effect = action.get("effect") if isinstance(action, dict) else None
    # La Chimère peut rejouer le Kraken : son effet est dans le sien.
    while isinstance(effect, dict) and effect.get("_") == "ChimeraEffect":
        effect = effect.get("effect")
    if not isinstance(effect, dict) or effect.get("_") != "KrakenEffect":
        return events
    extra = {"start": effect.get("start"), "path": effect.get("path", [])}
    return [
        {**e, **extra} if e.get("_") == "CreatureEffect" and e.get("creature") == "kraken" else e
        for e in events
    ]


def _wall(events: list[dict[str, Any]]) -> str:
    """Ce qu'a révélé un coup irréversible, pour le bouton « Revenir après … » du client."""
    kinds = {e.get("_") for e in events}
    if kinds & {"BattleStarted", "AssaultResolved"}:
        return "dice"
    if any(e.get("_") == "CreatureEffect" and e.get("creature") == "griffin" for e in events):
        return "griffin"
    if any(e.get("_") == "TrackReplaced" and e.get("drawn") is not None for e in events):
        return "draw"
    return "decision"  # retraite, ou autre décision d'un autre joueur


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
