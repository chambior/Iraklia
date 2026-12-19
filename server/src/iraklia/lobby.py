"""Game lobbies: seats, start, applying actions. Pure logic, no network.

A lobby has a fixed number of seats (that of an available map). Each player gets a seat token to
reconnect; real authentication will plug in there later (see docs/protocol.md).
The game starts when all seats are taken.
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
from .protocol import CodedError

log = logging.getLogger("iraklia.lobby")

_ROOM_ID = re.compile(r"^[A-Za-z0-9_-]{1,32}$")
MAX_NAME = 24

# A lobby idle for longer than this is neither resumed on restart nor kept when space runs
# short: never started, 24 h; game started (abandoned midway), 72 h.
IDLE_HOURS_WAITING = 24.0
IDLE_HOURS_STARTED = 72.0

# Rules for logs from before 1.0.3, which do not record them: those of versions 1.0.1 and 1.0.2.
LEGACY_RULES: dict[str, Any] = {"version": "1.0.2"}

# Colours of seats 1 to 5 until a player picks one
# (client/src/board_view.cpp, player_color).
SEAT_COLORS = ("#8a40c8", "#ecc828", "#3c6edc", "#d23737", "#3caa50")
# Minimum (RGB) distance between the chosen colour and another player's:
# they must be told apart.
MIN_COLOR_DISTANCE = 90.0
_HEX_COLOR = re.compile(r"#[0-9a-fA-F]{6}")


def _rgb(color: str) -> tuple[int, int, int]:
    return int(color[1:3], 16), int(color[3:5], 16), int(color[5:7], 16)


# Game recorder: receives one JSON dict per line (see docs/game-logs.md).
Recorder = Callable[[dict[str, Any]], None]


class LobbyError(CodedError):
    """Request refused (lobby full, invalid token, another player's action...)."""


@dataclass
class Seat:
    name: str
    token: str
    color: str | None = None  # "#rrggbb" chosen by the player (1.0.9); None: the seat's colour
    backdrop: str = "dark"  # backdrop of their pieces: "dark" or "light"


@dataclass
class _Saved:
    """Turn undo (docs/annulation.md): the state before a reversible move."""

    state: core.State  # copy of the game just before the move
    action: dict[str, Any]
    seq: int  # log line where the move is recorded (0 without a log)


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
            raise LobbyError(
                "nom de salon invalide (1 à 32 caractères : lettres, chiffres, - _)",
                "lobby.bad_room_name",
            )
        if players not in available_maps():
            raise LobbyError(
                f"pas de carte pour {players} joueurs", "board.no_map", players=players
            )
        self.id = room_id
        self.players = players
        self.rules = normalize_rules(rules)
        self.seats: list[Seat | None] = [None] * players
        self.game: core.State | None = None
        # The seed is enough to replay the game identically: same dice, same draw pile.
        self.seed = secrets.randbits(64) if seed is None else seed
        self._recorder = recorder
        self._seq = 0
        self.last_active = time.time()  # last log line (arrival, move, connection…)
        # Turn undo: one save per reversible move with the current god, most recent last.
        # Cleared on every irreversible move and at the next god; in memory only.
        self._undo: list[_Saved] = []
        # What closed off undo during this god (the "wall"): "griffin", "dice", "draw"
        # (card turned over by Zeus), "decision" (another player decided), "resume" (resumed
        # after a restart), or None (we can go back to the start of the god).
        self._undo_after: str | None = None

    @property
    def started(self) -> bool:
        return self.game is not None

    @property
    def finished(self) -> bool:
        return self.game is not None and self.game.phase == "finished"

    def idle(self, now: float | None = None) -> bool:
        """Finished, or idle for longer than its limit (see IDLE_HOURS_*)."""
        hours = IDLE_HOURS_STARTED if self.started else IDLE_HOURS_WAITING
        return self.finished or (now or time.time()) - self.last_active > hours * 3600

    def names(self) -> list[str | None]:
        return [s.name if s else None for s in self.seats]

    def colors(self) -> tuple[tuple[str, str] | None, ...]:
        """Colour chosen per seat (with its pieces' backdrop), None: the seat's colour."""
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
        """Player `seat` picks their colour ("#rrggbb", empty: the seat's colour) and their
        pieces' backdrop. Refused if it is too close to another player's colour."""
        if backdrop not in ("dark", "light"):
            raise LobbyError("fond des pions : « dark » ou « light »", "lobby.bad_backdrop")
        if color and not _HEX_COLOR.fullmatch(color):
            raise LobbyError("couleur attendue au format #rrggbb", "lobby.bad_color")
        seat_obj = self.seats[seat - 1]
        if seat_obj is None:
            raise LobbyError("place libre", "lobby.free_seat")
        wanted = color.lower() if color else SEAT_COLORS[(seat - 1) % len(SEAT_COLORS)]
        mine = _rgb(wanted)
        for other in range(1, self.players + 1):  # free seats included: their seat colour
            if other == seat:
                continue
            theirs = _rgb(self.color_of(other))
            distance = sum((a - b) ** 2 for a, b in zip(mine, theirs, strict=True)) ** 0.5
            if distance < MIN_COLOR_DISTANCE:
                taken = self.seats[other - 1]
                if taken is None:
                    raise LobbyError(
                        f"couleur trop proche de celle de la place {other} (libre)",
                        "lobby.color_too_close_free_seat",
                        seat=other,
                    )
                raise LobbyError(
                    f"couleur trop proche de celle de {taken.name}",
                    "lobby.color_too_close",
                    name=taken.name,
                )
        seat_obj.color = color.lower() if color else None
        seat_obj.backdrop = backdrop
        self._record("color", seat=seat, color=seat_obj.color, backdrop=backdrop)

    def join(self, name: str, token: str | None = None) -> tuple[int, str]:
        """Takes a seat (or takes back one's own with its token). Returns (player 1..N, token)."""
        if token is not None:
            for index, seat in enumerate(self.seats):
                if seat is not None and secrets.compare_digest(seat.token, token):
                    return index + 1, seat.token
            raise LobbyError("jeton inconnu pour ce salon", "lobby.unknown_token")
        name = name.strip()
        if not 1 <= len(name) <= MAX_NAME:
            raise LobbyError(
                f"le nom doit faire 1 à {MAX_NAME} caractères", "lobby.bad_name", max=MAX_NAME
            )
        if self.started:
            raise LobbyError("la partie a déjà commencé", "lobby.already_started")
        if any(s is not None and s.name == name for s in self.seats):
            raise LobbyError("ce nom est déjà pris dans le salon", "lobby.name_taken")
        for index, seat in enumerate(self.seats):  # pragma: no branch  (full => started)
            if seat is None:
                fresh = Seat(name, secrets.token_hex(16))
                self.seats[index] = fresh
                # The token is written to the log: it lets the game resume after a server
                # restart (see `restore`). So the log stays private.
                self._record(
                    "join",
                    players=self.players,
                    rules=self.rules,
                    seat=index + 1,
                    name=name,
                    token=fresh.token,
                )
                return index + 1, fresh.token
        raise LobbyError("salon complet", "lobby.full")  # pragma: no cover  (defensive)

    @property
    def full(self) -> bool:
        return all(s is not None for s in self.seats)

    def start(self) -> list[dict[str, Any]]:
        if self.started:
            raise LobbyError("la partie a déjà commencé", "lobby.already_started")
        if not self.full:
            raise LobbyError("il manque des joueurs", "lobby.missing_players")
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
        """The state as player `seat` can see it (see docs/protocol.md)."""
        assert self.game is not None
        view: dict[str, Any] = json.loads(self.game.view(seat))
        view["undo"] = len(self._undo)  # moves the acting player can still undo
        view["undo_after"] = self._undo_after  # how far `Revenir` goes back (None: start of god)
        return view

    @property
    def undoable(self) -> int:
        """Number of moves with the current god that can still be undone."""
        return len(self._undo)

    def act(self, player: int, action: dict[str, Any]) -> list[dict[str, Any]]:
        """Applies `player`'s action; the action must carry the player's own number."""
        if self.game is None:
            raise LobbyError("la partie n'a pas commencé", "lobby.not_started")
        if action.get("player") != player:
            self._record(
                "rejected",
                player=player,
                action=_loggable(action),
                reason="pas son numéro de joueur",
            )
            raise LobbyError("cette action ne vous appartient pas", "lobby.not_your_action")
        try:
            text = json.dumps(action)
        except (TypeError, ValueError) as exc:
            self._record("rejected", player=player, action=repr(action), reason=str(exc))
            raise LobbyError(
                f"action illisible : {exc}", "lobby.unreadable_action", detail=str(exc)
            ) from exc
        before = self.game.copy()
        try:
            raw, step = self.game.apply_turn(text)
        except core.IllegalAction as exc:  # the core consumes no dice when it refuses
            self._record("rejected", player=player, action=action, reason=str(exc))
            raise LobbyError(f"action refusée : {exc}", f"engine.{exc.code}") from exc
        except ValueError as exc:  # malformed action
            self._record("rejected", player=player, action=action, reason=f"mal formée : {exc}")
            raise LobbyError(
                f"action invalide : {exc}", "lobby.invalid_action", detail=str(exc)
            ) from exc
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
        """Keeps the undo stack up to date after a move (classified by the core)."""
        if step == "reversible":
            self._undo.append(_Saved(before, action, self._seq))
            return
        # irreversible, next god, or outside a god turn: no going back past this
        self._undo.clear()
        self._undo_after = _wall(events or []) if step == "irreversible" else None

    def undo(self, player: int, all_steps: bool = False) -> list[dict[str, Any]]:
        """Undoes `player`'s last move, or all moves with the current god (`all_steps`, button
        `Recommencer le tour`, "restart the turn").

        Only the player playing their god can undo, and only reversible moves played since
        the start of the god or since the last irreversible move (docs/annulation.md)."""
        if self.game is None:
            raise LobbyError("la partie n'a pas commencé", "lobby.not_started")
        if self.game.phase != "actions" or self.game.current_player != player:
            self._record("rejected", player=player, action={"_": "Undo"}, reason="pas son tour")
            raise LobbyError(
                "vous ne pouvez annuler que pendant votre tour de dieu", "lobby.undo_not_your_turn"
            )
        if not self._undo:
            self._record("rejected", player=player, action={"_": "Undo"}, reason="rien à annuler")
            raise LobbyError("rien à annuler", "lobby.nothing_to_undo")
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
        """Restores the state from before the last `count` moves; returns the TurnRewound event."""
        assert self.game is not None and 1 <= count <= len(self._undo)
        undone = self._undo[-count:]
        del self._undo[-count:]
        self.game.restore(undone[0].state)  # randomness carries on: it is not saved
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
        """Adds a line to the log (connections, invalid messages): no effect on the game."""
        self._record(kind, **fields)

    @classmethod
    def restore(cls, entries: list[dict[str, Any]], recorder: Recorder | None) -> Room | None:
        """Rebuilds a lobby from its log: seats, tokens, and the replayed game.

        Returns None if the log does not replay (old engine, log without players)."""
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
            return None  # log from before tokens: players have no seat to take back
        # The rules recorded at start (or at the first arrival); a log from before 1.0.3 has
        # none: use those of 1.0.2, to replay the game identically.
        noted = start if start is not None else joins[0]
        rules = noted.get("rules", LEGACY_RULES)
        room = cls(str(entries[0]["room"]), players, seed=seed, rules=rules)
        for e in joins:
            room.seats[int(e["seat"]) - 1] = Seat(str(e["name"]), str(e["token"]))
        for e in entries:  # chosen colours (1.0.9), the last one for each seat
            if e.get("kind") == "color" and room.seats[int(e["seat"]) - 1] is not None:
                chosen = room.seats[int(e["seat"]) - 1]
                assert chosen is not None
                chosen.color = e.get("color")
                chosen.backdrop = str(e.get("backdrop", "dark"))
        if start is not None:
            game, raw = core.start_game(load_board(players), room.seed, json.dumps(room.rules))
            # The setup must also replay identically (islands, gods, creatures drawn).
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
                    # An engine whose rules changed may accept the move but derive something else
                    # from it: we do not resume a game that does not replay identically.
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
                    # Undone moves stayed in the log (randomness advanced during them): we
                    # replayed them, and now undo them as during the game.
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
            room._undo.clear()  # the stack lives in memory: empty after a resume
            if game.phase == "actions":
                room._undo_after = "resume"  # mid-god: no going back past the resume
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
    """Lobby registry."""

    MAX_ROOMS = 200

    def __init__(self, recorder_for: Callable[[str], Recorder] | None = None) -> None:
        self.rooms: dict[str, Room] = {}
        self._recorder_for = recorder_for
        # Lobbies where someone is connected (provided by the hub): never dropped by purge().
        self.in_use: Callable[[Room], bool] = lambda room: False

    def restore(self, resumable: list[tuple[list[dict[str, Any]], Recorder]]) -> int:
        """Restores the lobbies from before a restart; returns how many were resumed.

        At most MAX_ROOMS lobbies, most recently active first: excess logs must not
        prevent opening new lobbies."""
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
            except Exception:  # a damaged log must not stop the server from starting
                log.exception("journal non repris : %s", entries[0].get("room") if entries else "?")
                continue
            if room is not None:
                self.rooms[room.id] = room
                count += 1
        return count

    def purge(self, now: float | None = None) -> int:
        """Drops finished or idle lobbies (see Room.idle); returns how many."""
        stale = [rid for rid, r in self.rooms.items() if r.idle(now) and not self.in_use(r)]
        for rid in stale:
            del self.rooms[rid]
        if stale:
            log.info("salons oubliés (terminés ou inactifs) : %d", len(stale))
        return len(stale)

    def room(self, room_id: str, players: int, rules: dict[str, Any] | None = None) -> Room:
        """The existing lobby (its rules stay its own), or a new lobby with `players` seats
        and these rules (the official rules if none are given)."""
        existing = self.rooms.get(room_id)
        if existing is not None:
            return existing
        if len(self.rooms) >= self.MAX_ROOMS:
            self.purge()
        if len(self.rooms) >= self.MAX_ROOMS:
            raise LobbyError("trop de salons ouverts", "lobby.too_many_rooms")
        created = Room(
            room_id,
            players,
            recorder=self._recorder_for(room_id) if self._recorder_for else None,
            rules=rules,
        )
        self.rooms[room_id] = created
        return created


def normalize_rules(rules: Any) -> dict[str, Any]:
    """Complete rules, checked by the core (missing fields: official rules)."""
    if rules is None:
        rules = {}
    if not isinstance(rules, dict):
        raise LobbyError("règles invalides : objet attendu", "lobby.rules_not_object")
    try:
        complete: dict[str, Any] = json.loads(core.rules(json.dumps(rules)))
    except (TypeError, ValueError) as exc:
        raise LobbyError(
            f"règles invalides : {exc}", "lobby.invalid_rules", detail=str(exc)
        ) from exc
    return complete


def with_kraken_path(events: list[dict[str, Any]], action: Any) -> list[dict[str, Any]]:
    """Adds to the Kraken's `CreatureEffect` its dive hex and path, taken from the action.

    The core only gives the destination hex; the client needs them to show the route. Added
    only to the events sent out: the log keeps the core's, to replay identically.
    """
    effect = action.get("effect") if isinstance(action, dict) else None
    # The Chimera can replay the Kraken: its effect is nested inside the Chimera's.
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
    """What an irreversible move revealed, for the client's `Revenir après …` button."""
    kinds = {e.get("_") for e in events}
    if kinds & {"BattleStarted", "AssaultResolved"}:
        return "dice"
    if any(e.get("_") == "CreatureEffect" and e.get("creature") == "griffin" for e in events):
        return "griffin"
    if any(e.get("_") == "TrackReplaced" and e.get("drawn") is not None for e in events):
        return "draw"
    return "decision"  # retreat, or another decision by another player


def _timestamp(entry: dict[str, Any]) -> float:
    """Time of a log line (0 if missing or unreadable)."""
    try:
        return float(entry.get("t", 0))
    except (TypeError, ValueError):
        return 0.0


def _loggable(value: Any) -> Any:
    """The value as is if it serializes to JSON, otherwise its repr (bytes…)."""
    try:
        json.dumps(value)
    except (TypeError, ValueError):
        return repr(value)
    return value
