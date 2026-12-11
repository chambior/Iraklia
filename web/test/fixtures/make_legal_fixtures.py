"""Génère legal.json : des listes d'actions légales réelles, une par situation de jeu.

À lancer avec le venv du serveur (le module iraklia_core compilé) :
    server/.venv/bin/python web/test/fixtures/make_legal_fixtures.py
Le moteur est déterministe : même graine, même fichier.
"""

import json
import random
from pathlib import Path

from iraklia._core import core, load_board

# situation -> (ensemble de types d'actions qui la caractérise)
WANTED = {
    "bids": {"PlaceBid"},
    "troops": {"RecruitTroops", "MoveTroops"},
    "fleets": {"RecruitFleets", "MoveFleets"},
    "priests": {"RecruitPriests", "BuyCreature"},
    "philosophers": {"RecruitPhilosophers", "Build"},
    "battle": {"Retreat", "Stand"},
}
EXTRA = {"replace": "ReplaceCreature", "apollo": None, "metropolis": "FoundMetropolis"}


def main() -> None:
    scenes: dict[str, dict] = {}
    for seed in range(400):
        for players in (2, 3, 5):
            game = core.new_game(load_board(players), seed)
            rng = random.Random(seed)
            for _ in range(2500):
                if game.phase == "finished":
                    break
                info = json.loads(game.legal_info())
                actions = info["actions"]
                kinds = {a["_"] for a in actions}
                for name, need in WANTED.items():
                    if name not in scenes and need <= kinds and len(actions) < 150:
                        scenes[name] = {"players": players, "seed": seed, **info}
                if "replace" not in scenes and "ReplaceCreature" in kinds and len(actions) < 150:
                    scenes["replace"] = {"players": players, "seed": seed, **info}
                if "metropolis" not in scenes and "FoundMetropolis" in kinds:
                    scenes["metropolis"] = {"players": players, "seed": seed, **info}
                if "apollo" not in scenes and any(
                    a["_"] == "EndTurn" and a["apollo_island"] for a in actions
                ):
                    scenes["apollo"] = {"players": players, "seed": seed, **info}
                busy = [a for a in actions if a["_"] != "EndTurn"]
                game.apply(json.dumps(rng.choice(busy if busy and rng.random() < 0.93 else actions)))
            if len(scenes) == len(WANTED) + len(EXTRA):
                break
        if len(scenes) == len(WANTED) + len(EXTRA):
            break
    missing = (set(WANTED) | set(EXTRA)) - set(scenes)
    assert not missing, f"situations introuvables : {missing}"
    out = Path(__file__).with_name("legal.json")
    out.write_text(json.dumps(scenes, indent=1, sort_keys=True, ensure_ascii=False) + "\n")
    for name, s in sorted(scenes.items()):
        print(name, s["players"], "joueurs,", len(s["actions"]), "actions")


main()
