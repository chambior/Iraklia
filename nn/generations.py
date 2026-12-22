"""Générations du réseau de valeur : auto-jeu d'un bot qui cherche (`plan`), affinage, match contre le réseau en place.

    nn/.venv/Scripts/python nn/generations.py --players 2 --dir nn/data/gen2p --weights bots/weights/tuned-n2.json \
        --start bots/weights/value-v6.bin --replay "nn/data/night3/self-n2-*.bin"

Chaque génération :
1. auto-jeu : le bot `--bot` (par défaut `plan:100000:43`) joue avec le meilleur réseau, par tranches de
   `--chunk` parties, pendant `--selfplay-hours` ;
2. affinage du meilleur réseau (`train.py --init`) sur les parties des `--window` dernières générations,
   plus `--replay-files` fichiers anciens tirés au sort (pour ne pas oublier) ;
3. match : candidat contre meilleur, mêmes bot et poids, `--games` parties ; gardé s'il dépasse
   `--accept` %, ou, entre `--doubt` et `--accept`, si une deuxième série le porte à `--accept2` % sur l'ensemble.
Tous les `--anchor-every` réseaux gardés, le meilleur rejoue contre le réseau de départ (mesure seulement).

Tout reprend là où ça s'était arrêté (state.json, tranches déjà écrites). Le nombre de threads est relu
dans `<dir>/threads.txt` avant chaque tranche ; un fichier `<dir>/stop` arrête la boucle après l'étape en cours.
Les programmes tournent en priorité basse, et le PC ne se met pas en veille tant que la boucle tourne.
"""

from __future__ import annotations

import argparse
import ctypes
import glob
import json
import os
import random
import shutil
import subprocess
import sys
import time
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BIN = ROOT / "build-core" / "bin" / "Release"
PYTHON = ROOT / "nn" / ".venv" / "Scripts" / "python.exe"
LOW = getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0)


class Loop:
    def __init__(self, args: argparse.Namespace) -> None:
        self.args = args
        self.bin = Path(args.bin)
        self.dir: Path = args.dir
        self.dir.mkdir(parents=True, exist_ok=True)
        self.state_path = self.dir / "state.json"
        if self.state_path.exists():
            self.state = json.loads(self.state_path.read_text(encoding="utf-8"))
        else:
            start = self.dir / "net-0.bin"
            shutil.copyfile(args.start, start)
            self.state = {"generation": 1, "best": str(start), "best_generation": 0, "start": str(args.start),
                          "accepted": 0, "history": []}
            self.save()

    def save(self) -> None:
        tmp = self.state_path.with_suffix(".tmp")
        tmp.write_text(json.dumps(self.state, indent=2, ensure_ascii=False), encoding="utf-8")
        tmp.replace(self.state_path)

    def log(self, text: str) -> None:
        line = f"{datetime.now():%d/%m %H:%M:%S} {text}"
        print(line, flush=True)
        with (self.dir / "log.txt").open("a", encoding="utf-8") as f:
            f.write(line + "\n")

    def threads(self) -> int:
        try:
            return max(1, min(16, int((self.dir / "threads.txt").read_text().strip())))
        except (OSError, ValueError):
            return self.args.threads

    def stopping(self) -> bool:
        return (self.dir / "stop").exists()

    def spec(self, net: str) -> str:
        return f"{self.args.bot}@{self.args.weights}#{net}"

    def run(self, command: list[str], out: Path) -> int:
        with out.open("w", encoding="utf-8") as f:
            return subprocess.run(command, stdout=f, stderr=subprocess.STDOUT, cwd=ROOT, creationflags=LOW,
                                  env={**os.environ, "PYTHONIOENCODING": "utf-8"}).returncode

    # --- 1. auto-jeu -------------------------------------------------------------------------------
    def selfplay(self, gen: int) -> None:
        folder = self.dir / f"gen{gen}"
        folder.mkdir(exist_ok=True)
        key = f"selfplay_until_{gen}"
        if key not in self.state:
            self.state[key] = time.time() + self.args.selfplay_hours * 3600
            self.save()
        chunk = len(list(folder.glob("self-*.bin")))
        while time.time() < self.state[key] and not self.stopping():
            out = folder / f"self-{chunk}.bin"
            tmp = folder / f"self-{chunk}.part"
            seed = 1_000_000 * gen + 1000 * chunk + self.args.seed
            # Mises (encodage version 2) : cible à court terme et professeur jugés par le meilleur réseau, mises
            # explorées. Sans ces options, la commande est celle d'avant.
            extra: list[str] = []
            if self.args.short_target or self.args.teach > 0:
                extra += ["--net", str(self.state["best"])]
            if self.args.explore_bids > 0:
                extra += ["--explore-bids", str(self.args.explore_bids)]
            if self.args.sample_auction >= 0:
                extra += ["--sample-auction", str(self.args.sample_auction)]
            if self.args.teach > 0:
                extra += ["--teach", str(self.args.teach), "--teach-rollouts", str(self.args.teach_rollouts)]
            code = self.run([str(self.bin / "iraklia-selfplay.exe"), "--games", str(self.args.chunk), "--players",
                             str(self.args.players), "--sample", str(self.args.sample), "--seed", str(seed),
                             "--threads", str(self.threads()), "--bots", self.spec(self.state["best"]),
                             "--weights", str(self.args.weights), "--out", str(tmp), *extra],
                            folder / f"self-{chunk}.log")
            if code != 0:
                self.log(f"génération {gen} : auto-jeu en erreur (code {code}), tranche {chunk} refaite dans 60 s")
                time.sleep(60)
                continue
            tmp.replace(out)
            chunk += 1
        self.log(f"génération {gen} : auto-jeu fini, {chunk} tranches de {self.args.chunk} parties")

    # --- 2. affinage -------------------------------------------------------------------------------
    def train(self, gen: int) -> Path:
        candidate = self.dir / f"net-{gen}.bin"
        if candidate.exists():
            return candidate
        recent: list[str] = []
        for g in range(max(1, gen - self.args.window + 1), gen + 1):
            recent += sorted(str(p) for p in (self.dir / f"gen{g}").glob("self-*.bin"))
        old = sorted(glob.glob(self.args.replay)) if self.args.replay else []
        replay = random.Random(gen).sample(old, min(self.args.replay_files, len(old)))
        log = self.dir / f"train-{gen}.log"
        code = self.run([str(PYTHON), "nn/train.py", *recent, *replay, "--init", self.state["best"],
                         "--lr", str(self.args.lr), "--epochs", str(self.args.epochs), "--dropout", "0.5",
                         "--weight-decay", "0.01", "--seed", str(gen), "--out", str(candidate)], log)
        lines = [l.strip() for l in log.read_text(encoding="utf-8", errors="replace").splitlines()
                 if "départ" in l or "meilleure validation" in l]
        self.log(f"génération {gen} : affinage sur {len(recent)} tranches + {len(replay)} anciennes, "
                 f"code {code} ; {' ; '.join(lines)}")
        if code != 0 or not candidate.exists():
            raise SystemExit(f"affinage en erreur, voir {log}")
        return candidate

    # --- 3. match ----------------------------------------------------------------------------------
    def arena(self, tested: str, field: str, games: int, seed: int, out: Path) -> float:
        a, b = self.spec(tested), self.spec(field)
        bots = [a] + [b] * (self.args.players - 1)
        code = self.run([str(self.bin / "iraklia-arena.exe"), "--games", str(games), "--players", str(self.args.players),
                         "--seed", str(seed), "--threads", str(self.threads()), "--bots", ",".join(bots)], out)
        for line in out.read_text(encoding="utf-8", errors="replace").splitlines():
            parts = line.split()
            if parts and parts[0] == a and parts[-1] == "%":
                return float(parts[-2])
        raise SystemExit(f"match illisible (code {code}), voir {out}")

    def generation(self, gen: int) -> None:
        self.selfplay(gen)
        if self.stopping():
            return
        candidate = self.train(gen)
        best = self.state["best"]
        even = 100.0 / self.args.players
        if candidate.read_bytes() == Path(best).read_bytes():  # l'affinage n'a rien amélioré : pas de match
            self.log(f"génération {gen} : candidat identique à net-{self.state['best_generation']}, rejeté sans match")
            self.state["history"].append({"generation": gen, "share": 0.0, "games": 0, "accepted": False,
                                          "against": self.state["best_generation"], "identical": True,
                                          "time": datetime.now().isoformat(timespec="minutes")})
            self.state["generation"] = gen + 1
            self.save()
            return
        first = self.state.get(f"match_{gen}")
        if first is None:
            first = self.arena(str(candidate), best, self.args.games, 7000 + 10 * gen, self.dir / f"arena-{gen}.txt")
            self.state[f"match_{gen}"] = first
            self.save()
        self.log(f"génération {gen} : candidat contre net-{self.state['best_generation']}, {first} % "
                 f"sur {self.args.games} (égalité {even:.1f} %)")
        total, games = first, self.args.games
        if self.args.doubt <= first < self.args.accept:
            second = self.arena(str(candidate), best, self.args.games, 7005 + 10 * gen, self.dir / f"arena-{gen}b.txt")
            total, games = (first + second) / 2, 2 * self.args.games
            self.log(f"génération {gen} : deuxième série {second} %, ensemble {total:.1f} % sur {games}")
            accepted = total >= self.args.accept2
        else:
            accepted = first >= self.args.accept
        entry = {"generation": gen, "share": round(total, 2), "games": games, "accepted": accepted,
                 "against": self.state["best_generation"], "time": datetime.now().isoformat(timespec="minutes")}
        if accepted:
            self.state["best"], self.state["best_generation"] = str(candidate), gen
            self.state["accepted"] += 1
            self.log(f"génération {gen} : GARDÉ, net-{gen} devient le meilleur")
            if self.state["accepted"] % self.args.anchor_every == 0:
                anchor = self.arena(str(candidate), self.state["start"], self.args.games, 9100 + gen,
                                    self.dir / f"anchor-{gen}.txt")
                entry["vs_start"] = anchor
                self.log(f"génération {gen} : net-{gen} contre le réseau de départ, {anchor} %")
        else:
            self.log(f"génération {gen} : rejeté, net-{self.state['best_generation']} reste")
        self.state["history"].append(entry)
        self.state["generation"] = gen + 1
        self.save()

    def loop(self) -> None:
        ctypes.windll.kernel32.SetThreadExecutionState(0x80000001)  # pas de veille tant qu'on tourne
        self.log(f"début : génération {self.state['generation']}, meilleur {self.state['best']}")
        while not self.stopping() and self.state["generation"] <= self.args.max_generations:
            self.generation(self.state["generation"])
        self.log("arrêt demandé" if self.stopping() else "fin des générations")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--players", type=int, required=True)
    parser.add_argument("--dir", type=Path, required=True)
    parser.add_argument("--weights", type=Path, required=True)
    parser.add_argument("--start", type=Path, required=True)
    parser.add_argument("--bot", default="plan:100000:43")
    parser.add_argument("--replay", default="")
    parser.add_argument("--replay-files", type=int, default=20)
    parser.add_argument("--selfplay-hours", type=float, default=2.5)
    parser.add_argument("--chunk", type=int, default=48)
    parser.add_argument("--sample", type=float, default=0.3)
    parser.add_argument("--window", type=int, default=3)
    parser.add_argument("--lr", type=float, default=3e-4)
    parser.add_argument("--epochs", type=int, default=6)
    parser.add_argument("--games", type=int, default=400)
    parser.add_argument("--accept", type=float, default=55.0)
    parser.add_argument("--doubt", type=float, default=51.0)
    parser.add_argument("--accept2", type=float, default=53.5)
    parser.add_argument("--anchor-every", type=int, default=2)
    parser.add_argument("--max-generations", type=int, default=1000)
    parser.add_argument("--threads", type=int, default=12)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--bin", type=Path, default=BIN, help="dossier des exécutables (iraklia-selfplay, iraklia-arena)")
    parser.add_argument("--short-target", action="store_true",
                        help="auto-jeu : écrit la cible à court terme (début du cycle suivant, jugé par le meilleur réseau)")
    parser.add_argument("--explore-bids", type=float, default=0.0, help="auto-jeu : part des mises tirées au hasard")
    parser.add_argument("--sample-auction", type=float, default=-1.0,
                        help="auto-jeu : part des positions de mises gardées (défaut : --sample)")
    parser.add_argument("--teach", type=float, default=0.0,
                        help="auto-jeu : part des mises où la recherche complète sert de professeur")
    parser.add_argument("--teach-rollouts", type=int, default=2)
    args = parser.parse_args()
    Loop(args).loop()


if __name__ == "__main__":
    sys.exit(main())
