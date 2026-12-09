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
