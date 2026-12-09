"""Lance un prototype jouable en local : serveur + robots + client graphique.

    py tools/dev_game.py            (Windows)
    python3 tools/dev_game.py       (Linux, macOS)

Prérequis : serveur installé dans server/.venv et client compilé (voir README). Dans le client,
laissez le serveur et le salon, entrez un nom, cliquez « Rejoindre ». Fermer le client arrête tout.
Bibliothèque standard uniquement : aucune dépendance à installer pour ce script.
"""

from __future__ import annotations

import argparse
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


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--port", type=int, default=39039)
    parser.add_argument("--room", default="salle")
    parser.add_argument("--bots", type=int, default=4)
    parser.add_argument("--delay", type=float, default=0.6, help="pause des robots entre coups (s)")
    parser.add_argument("--no-client", action="store_true", help="ne pas lancer le client")
    args = parser.parse_args()

    python, client = server_python(), client_exe()
    url = f"ws://127.0.0.1:{args.port}"
    children: list[subprocess.Popen[bytes]] = []
    try:
        children.append(
            subprocess.Popen([str(python), "-m", "iraklia.server", "--port", str(args.port)],
                             cwd=ROOT / "server")
        )
        time.sleep(1.5)
        children.append(
            subprocess.Popen(
                [str(python), "-m", "iraklia.bot", "--url", url, "--room", args.room,
                 "--count", str(args.bots), "--delay", str(args.delay)],
                cwd=ROOT / "server",
            )
        )
        print(f"Serveur sur {url}, {args.bots} robots dans le salon '{args.room}'.")
        print(f"Dans le client : Serveur = {url}, Salon = {args.room}, un nom, puis Rejoindre.")
        if args.no_client:
            print("Ctrl+C pour arrêter.")
            children[0].wait()
        else:
            subprocess.run([str(client)], check=False)
    except KeyboardInterrupt:
        pass
    finally:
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
