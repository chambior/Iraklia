"""The "Gameboy" sounds: one short, recognisable synthetic WAV per sound in the catalogue (1.0.6).

These were the game's first sounds, kept for the long term as a separate sound set (F1 menu > `Son`,
checkbox `Sons Gameboy`), and the fallback voice for any sound that has no real file yet.

The catalogue is read from `client/src/sound_plan.hpp` (ids and variant counts): one file
`<id>.wav`, or `<id>_1.wav` ... `<id>_n.wav` for sounds with variants, in `client/assets/sounds/gameboy/`.
Simple synthesis (standard library only): chimes for coins, noise for cards, clicks for dice,
notes elsewhere. Real sounds go in `client/assets/sounds/`.

    py tools/make_placeholder_sounds.py
"""
from __future__ import annotations

import hashlib
import math
import random
import re
import struct
import sys
import wave
from pathlib import Path

RATE = 22050
ROOT = Path(__file__).resolve().parent.parent
CATALOG = ROOT / "client" / "src" / "sound_plan.hpp"
OUT = ROOT / "client" / "assets" / "sounds" / "gameboy"


def catalog() -> list[tuple[str, int]]:
    """(id, variants) of each sound in kSounds."""
    text = CATALOG.read_text(encoding="utf-8")
    body = text[text.index("kSounds[] = {"):text.index("};", text.index("kSounds[] = {"))]
    sounds = []
    for m in re.finditer(r'\{"([a-z_]+)",\s*Category::\w+,\s*"[^"]*",\s*"[^"]*"((?:,\s*[0-9.]+f?)*)\}', body):
        tail = re.search(r',\s*(\d+)$', m.group(2))  # last number without "f": the variants
        sounds.append((m.group(1), int(tail.group(1)) if tail else 1))
    return sounds


def env(i: int, n: int, attack: float = 0.005, decay: float = 0.0) -> float:
    t = i / RATE
    a = min(1.0, t / attack) if attack > 0 else 1.0
    d = math.exp(-t / decay) if decay > 0 else max(0.0, 1.0 - i / n)
    return a * d


def tone(freqs: list[float], dur: float, decay: float, amp: float = 0.3) -> list[float]:
    n = int(dur * RATE)
    return [amp * env(i, n, decay=decay) * sum(math.sin(2 * math.pi * f * i / RATE) for f in freqs) / len(freqs) for i in range(n)]


def notes(seq: list[float], step: float, dur: float, amp: float = 0.25) -> list[float]:
    n = int((step * (len(seq) - 1) + dur) * RATE)
    out = [0.0] * n
    for k, f in enumerate(seq):
        start = int(k * step * RATE)
        for i, v in enumerate(tone([f, f * 2], dur, dur / 3, amp)):
            if start + i < n:
                out[start + i] += v
    return out


def noise(dur: float, amp: float, rng: random.Random, smooth: float = 0.5) -> list[float]:
    n = int(dur * RATE)
    out, prev = [], 0.0
    for i in range(n):
        prev = smooth * prev + (1 - smooth) * rng.uniform(-1, 1)
        out.append(amp * prev * env(i, n, attack=0.002))
    return out


def synth(sid: str, variant: int) -> list[float]:
    seed = int(hashlib.sha1(f"{sid}:{variant}".encode()).hexdigest()[:8], 16)
    rng = random.Random(seed)
    base = 220 * 2 ** ((seed % 24) / 12)  # pitch specific to each sound
    if sid == "coin":
        f = 2300 + 260 * variant
        return tone([f, f * 1.51, f * 2.03], 0.22, 0.06, 0.28)
    if sid in ("card", "card_discard"):
        return noise(0.09 + 0.02 * variant, 0.35, rng, 0.3)
    if sid == "card_flip":
        return noise(0.12, 0.3, rng, 0.6) + tone([900], 0.05, 0.01, 0.3)
    if sid == "dice":
        out: list[float] = []
        for _ in range(3 + variant):
            out += tone([rng.uniform(1200, 2500)], 0.03, 0.006, 0.4) + [0.0] * int(rng.uniform(0.03, 0.08) * RATE)
        return out
    if sid == "ui_hover":
        return tone([180], 0.04, 0.01, 0.12)
    if sid == "ui_click":
        return tone([520, 260], 0.06, 0.012, 0.3)
    if sid == "ui_refuse":
        n = int(0.33 * RATE)
        return [0.25 * env(i, n) * math.sin(2 * math.pi * (660 - 300 * i / n) * i / RATE) for i in range(n)]
    if sid in ("toast_open", "toast_close"):
        return noise(0.07, 0.15, rng, 0.8)
    if sid == "turn_start":
        return notes([523, 659, 784], 0.12, 0.35)
    if sid == "turn_reminder":
        return tone([130, 261, 392], 1.4, 0.45, 0.35)
    if sid == "turn_reminder_special":
        return notes([392, 330, 392, 523], 0.15, 0.3)
    if sid in ("game_start", "victory"):
        return notes([392, 523, 659, 784, 1046] if sid == "victory" else [262, 392, 523], 0.14, 0.5)
    if sid.startswith("god_"):
        return notes([base, base * 1.25, base * 1.5], 0.18, 0.6)
    if sid in ("player_join", "player_leave"):
        return notes([440, 554] if sid == "player_join" else [554, 440], 0.1, 0.25)
    # everything else: two notes at the sound's own pitch
    return notes([base, base * 1.5], 0.1, 0.3)


def write(path: Path, samples: list[float]) -> None:
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1.0, min(1.0, s)) * 32767)) for s in samples))


def main() -> int:
    OUT.mkdir(parents=True, exist_ok=True)
    written = 0
    for sid, variants in catalog():
        names = [f"{sid}.wav"] if variants == 1 else [f"{sid}_{k}.wav" for k in range(1, variants + 1)]
        for k, name in enumerate(names, 1):
            write(OUT / name, synth(sid, k))
            written += 1
    print(f"{written} sons Gameboy écrits -> {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
