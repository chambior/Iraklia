"""Journal des parties : un fichier JSON Lines par salon (voir docs/game-logs.md)."""

from __future__ import annotations

import json
import re
import time
from collections.abc import Callable
from pathlib import Path

from .lobby import Recorder


def file_recorders(directory: Path) -> Callable[[str], Recorder]:
    """Fabrique d'enregistreurs : `factory(room_id)` écrit dans `directory/<date>-<salon>.jsonl`."""

    def factory(room_id: str) -> Recorder:
        safe = re.sub(r"[^A-Za-z0-9_-]", "_", room_id)
        stamp = time.strftime("%Y%m%d-%H%M%S", time.gmtime())
        path = directory / f"{stamp}-{safe}.jsonl"

        def record(entry: dict[str, object]) -> None:
            directory.mkdir(parents=True, exist_ok=True)
            with path.open("a", encoding="utf-8", newline="\n") as f:
                f.write(json.dumps(entry, ensure_ascii=False, separators=(",", ":")) + "\n")

        return record

    return factory


def append_recorder(path: Path) -> Recorder:
    """Enregistreur qui continue un journal existant (partie reprise après un redémarrage)."""

    def record(entry: dict[str, object]) -> None:
        with path.open("ab+") as f:
            if f.tell() > 0:
                f.seek(-1, 2)
                if f.read(1) != b"\n":  # dernière ligne coupée par un arrêt brutal : on la clôt
                    f.write(b"\n")
            line = json.dumps(entry, ensure_ascii=False, separators=(",", ":")) + "\n"
            f.write(line.encode("utf-8"))

    return record


def _finished(entries: list[dict[str, object]]) -> bool:
    return any("GameWon" in json.dumps(e.get("events", [])) for e in entries)


def load_resumable(
    directory: Path, max_idle_hours: float = 24.0
) -> list[tuple[list[dict[str, object]], Recorder]]:
    """Journaux de parties à reprendre : non terminées, la plus récente par salon.

    Un salon jamais démarré n'est repris que s'il a servi il y a moins de `max_idle_hours`."""
    latest: dict[str, tuple[list[dict[str, object]], Path]] = {}
    for path in sorted(directory.glob("*.jsonl")):
        entries: list[dict[str, object]] = []
        for line in path.read_text(encoding="utf-8").splitlines():
            try:
                entries.append(json.loads(line))
            except ValueError:
                continue  # ligne coupée par un arrêt brutal
        if not entries or _finished(entries):
            continue
        started = any(e.get("kind") == "start" for e in entries)
        idle = time.time() - float(str(entries[-1].get("t", 0)))
        if not started and idle > max_idle_hours * 3600:
            continue
        latest[str(entries[0]["room"])] = (entries, path)
    return [(entries, append_recorder(path)) for entries, path in latest.values()]
