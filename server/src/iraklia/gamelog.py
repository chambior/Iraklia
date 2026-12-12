"""Journal des parties : un fichier JSON Lines par salon (voir docs/game-logs.md)."""

from __future__ import annotations

import json
import logging
import os
import re
import time
from collections.abc import Callable
from pathlib import Path

from .lobby import IDLE_HOURS_STARTED, IDLE_HOURS_WAITING, Recorder

log = logging.getLogger("iraklia.gamelog")

# Les journaux contiennent les jetons de siège : lisibles par le seul compte du serveur.
_DIR_MODE = 0o700
_FILE_MODE = 0o600


def _line(entry: dict[str, object]) -> bytes:
    # default=repr : une valeur non sérialisable (octets d'un message illisible) ne doit pas faire
    # tomber la connexion de celui qui l'envoie
    return (
        json.dumps(entry, ensure_ascii=False, separators=(",", ":"), default=repr) + "\n"
    ).encode()


def _open_append(path: Path) -> int:
    path.parent.mkdir(mode=_DIR_MODE, parents=True, exist_ok=True)
    fd = os.open(
        path, os.O_RDWR | os.O_APPEND | os.O_CREAT | getattr(os, "O_BINARY", 0), _FILE_MODE
    )
    if os.name != "nt":  # Unix (Windows ignore ces droits) : fichier d'avant cette règle, resserré
        os.fchmod(fd, _FILE_MODE)
    return fd


def file_recorders(directory: Path) -> Callable[[str], Recorder]:
    """Fabrique d'enregistreurs : `factory(room_id)` écrit dans `directory/<date>-<salon>.jsonl`."""

    def factory(room_id: str) -> Recorder:
        safe = re.sub(r"[^A-Za-z0-9_-]", "_", room_id)
        stamp = time.strftime("%Y%m%d-%H%M%S", time.gmtime())
        path = directory / f"{stamp}-{safe}.jsonl"

        def record(entry: dict[str, object]) -> None:
            fd = _open_append(path)
            try:
                os.write(fd, _line(entry))
            finally:
                os.close(fd)

        return record

    return factory


def append_recorder(path: Path) -> Recorder:
    """Enregistreur qui continue un journal existant (partie reprise après un redémarrage)."""

    def record(entry: dict[str, object]) -> None:
        fd = _open_append(path)
        try:
            size = os.fstat(fd).st_size
            if size > 0:
                os.lseek(fd, size - 1, os.SEEK_SET)
            if size > 0 and os.read(fd, 1) != b"\n":
                os.write(fd, b"\n")  # dernière ligne coupée par un arrêt brutal : on la clôt
            os.write(fd, _line(entry))
        finally:
            os.close(fd)

    return record


def _finished(entries: list[dict[str, object]]) -> bool:
    return any("GameWon" in json.dumps(e.get("events", []), default=repr) for e in entries)


def _read(path: Path) -> list[dict[str, object]]:
    """Les lignes lisibles d'un journal : octets abîmés remplacés, lignes coupées ou qui ne sont
    pas des objets ignorées (arrêt brutal au milieu d'une écriture)."""
    entries: list[dict[str, object]] = []
    for raw in path.read_bytes().split(b"\n"):
        try:
            entry = json.loads(raw.decode("utf-8", errors="replace"))
        except ValueError:
            continue
        if isinstance(entry, dict):
            entries.append(entry)
    return entries


def _when(entry: dict[str, object]) -> float:
    try:
        return float(str(entry.get("t", 0)))
    except ValueError:
        return 0.0


def load_resumable(
    directory: Path,
    max_idle_hours: float = IDLE_HOURS_WAITING,
    max_idle_hours_started: float = IDLE_HOURS_STARTED,
) -> list[tuple[list[dict[str, object]], Recorder]]:
    """Journaux de parties à reprendre : non terminées, récentes, la plus récente par salon.

    Un salon n'est repris que s'il a servi il y a moins de `max_idle_hours` (jamais démarré) ou de
    `max_idle_hours_started` (partie commencée, sans doute abandonnée au-delà). Un journal
    illisible est ignoré (avertissement) : il ne doit jamais empêcher le serveur de démarrer."""
    latest: dict[str, tuple[list[dict[str, object]], Path]] = {}
    now = time.time()
    for path in sorted(directory.glob("*.jsonl")):
        try:
            entries = _read(path)
            if not entries or _finished(entries):
                continue
            room = entries[0].get("room")
            if not isinstance(room, str):
                continue
            started = any(e.get("kind") == "start" for e in entries)
            limit = max_idle_hours_started if started else max_idle_hours
            if now - _when(entries[-1]) > limit * 3600:
                continue
            latest[room] = (entries, path)
        except Exception:  # noqa: BLE001 — un fichier abîmé ou illisible ne bloque pas les autres
            log.exception("journal ignoré : %s", path.name)
    return [(entries, append_recorder(path)) for entries, path in latest.values()]
