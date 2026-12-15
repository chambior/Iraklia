"""Lance un prototype jouable en local : serveur + robots + client graphique.

    py tools/dev_game.py            (Windows)
    python3 tools/dev_game.py       (Linux, macOS)

Prérequis : serveur installé dans server/.venv et client compilé (voir README). Dans le client,
le client rejoint le salon tout seul. Fermer le client arrête tout. Rejouer une vraie partie :
    py tools/dev_game.py --replay journal.jsonl --upto N --seat S   (voir dev_scenario_server.py)
Bibliothèque standard uniquement : aucune dépendance à installer pour ce script.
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
    """Nombre de joueurs d'un journal de partie (ligne start)."""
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
    parser.add_argument("--players", type=int, help="places (rejeu : celles du journal ; sinon 5)")
    parser.add_argument("--bots", type=int, help="robots (par défaut : toutes les places sauf une)")
    parser.add_argument("--name", default="Moi", help="votre nom (le client rejoint tout seul)")
    parser.add_argument("--delay", type=float, default=0.6, help="pause des robots entre coups (s)")
    parser.add_argument("--no-client", action="store_true", help="ne pas lancer le client")
    parser.add_argument("--replay", help="journal de partie (.jsonl) à rejouer jusqu'à --upto")
    parser.add_argument("--upto", type=int, default=10**9, help="dernier coup rejoué (champ s)")
    parser.add_argument("--seat", type=int, default=0, help="place gardée pour vous (rejeu)")
    parser.add_argument("--scenario",
                        choices=["poseidon", "riche", "annulation", "surenchere", "victoire", "defaite",
                                 "dryade"],
                        help="situation préparée : voir tools/dev_scenario_server.py")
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
            time.sleep(2)  # les robots créent le salon (avec son nombre de places) avant le client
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
