"""Runs a playable prototype locally: server + bots + graphical client.

    py tools/dev_game.py            (Windows)
    python3 tools/dev_game.py       (Linux, macOS)

Requirements: server installed in server/.venv and client built (see README). The client
joins the lobby by itself. Closing the client stops everything. To replay a real game:
    py tools/dev_game.py --replay log.jsonl --upto N --seat S   (see dev_scenario_server.py)
Standard library only: nothing to install for this script.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def server_python() -> Path:
    candidates = [ROOT / "server/.venv/Scripts/python.exe", ROOT / "server/.venv/bin/python"]
    found = next((c for c in candidates if c.exists()), None)
    if found is None:
        sys.exit("environnement du serveur introuvable (server/.venv) : voir le README")
    return found


def client_exe() -> Path:
    candidates = [
        ROOT / "build/bin/Release/iraklia-client.exe",
        ROOT / "build/bin/iraklia-client",
        ROOT / "build/bin/Release/iraklia-client",
    ]
    found = next((c for c in candidates if c.exists()), None)
    if found is None:
        sys.exit("client introuvable (build/bin/...) : compilez-le, voir le README")
    return found


def log_players(path: Path) -> int:
    """Player count of a game log (start line)."""
    with path.open(encoding="utf-8") as f:
        for line in f:
            entry = json.loads(line)
            if entry.get("kind") == "start":
                return int(entry["players"])
    sys.exit(f"{path} : pas de ligne start")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--port", type=int, default=39039)
    parser.add_argument("--room", default="salle")
    parser.add_argument("--players", type=int, help="seats (replay: those of the log; else 5)")
    parser.add_argument("--bots", type=int, help="bots (default: every seat but one)")
    parser.add_argument("--name", default="Moi", help="your name (the client joins by itself)")
    parser.add_argument("--delay", type=float, default=0.6, help="bot pause between moves (s)")
    parser.add_argument("--no-client", action="store_true", help="do not start the client")
    parser.add_argument("--replay", help="game log (.jsonl) to replay up to --upto")
    parser.add_argument("--upto", type=int, default=10**9, help="last move replayed (field s)")
    parser.add_argument("--seat", type=int, default=0, help="seat kept for you (replay)")
    parser.add_argument("--scenario",
                        choices=["poseidon", "riche", "annulation", "surenchere", "victoire", "defaite",
                                 "dryade"],
                        help="prepared situation: see tools/dev_scenario_server.py")
    args = parser.parse_args()
    if args.players is None:
        args.players = log_players(Path(args.replay)) if args.replay else 5
    if args.bots is None:
        args.bots = args.players - 1

    python, client = server_python(), client_exe()
    url = f"ws://127.0.0.1:{args.port}"
    children: list[subprocess.Popen[bytes]] = []
    logs = ROOT / "logs"
    logs.mkdir(exist_ok=True)
    server_log = (logs / "server.log").open("w", encoding="utf-8")
    bots_log = (logs / "bots.log").open("w", encoding="utf-8")
    try:
        if args.replay:
            mode = ["../tools/dev_scenario_server.py", "--replay", str(Path(args.replay).resolve()),
                    "--upto", str(args.upto), "--seat", str(args.seat)]
        elif args.scenario:
            mode = ["../tools/dev_scenario_server.py", "--scenario", args.scenario]
        else:
            mode = ["-m", "iraklia.server"]
        children.append(
            subprocess.Popen(
                [str(python), *mode, "--port", str(args.port)],
                cwd=ROOT / "server",
                stdout=server_log,
                stderr=subprocess.STDOUT,
            )
        )
        time.sleep(1.5)
        children.append(
            subprocess.Popen(
                [str(python), "-m", "iraklia.bot", "--url", url, "--room", args.room,
                 "--count", str(args.bots), "--players", str(args.players),
                 "--delay", str(args.delay)],
                cwd=ROOT / "server",
                stdout=bots_log,
                stderr=subprocess.STDOUT,
            )
        )
        print(f"Serveur sur {url}, {args.bots} robots dans le salon '{args.room}'.")
        print(f"Journaux : {logs} (server.log, bots.log, client.log)")
        print(f"Le client rejoint le salon sous le nom {args.name!r}.")
        if args.no_client:
            print("Ctrl+C pour arrêter.")
            children[0].wait()
        else:
            time.sleep(2)  # the bots create the lobby (with its seat count) before the client
            subprocess.run([str(client), "--auto-join", url, args.room, args.name], cwd=ROOT,
                           check=False)
    except KeyboardInterrupt:
        pass
    finally:
        server_log.close()
        bots_log.close()
        for child in children:
            if child.poll() is None:
                child.terminate()
        for child in children:
            try:
                child.wait(timeout=5)
            except subprocess.TimeoutExpired:
                child.kill()


if __name__ == "__main__":
    main()
