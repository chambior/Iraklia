"""Génère un état de partie « avec un peu de tout » pour les captures du client.

Usage : py tools/demo_state.py [carte.json] [sortie.json]
        build/bin/Release/iraklia-client.exe --board <carte> --state <sortie> --screenshot out.png

Toutes les îles sont possédées (sauf une neutre), avec bâtiments de chaque type, une Métropole,
des armées et flottes de tailles variées, une figurine, le Kraken et des marqueurs d'Apollon.
Déterministe : mêmes entrées, même image, pour comparer d'une version à l'autre.
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

BUILDINGS = ["port", "fortress", "temple", "university"]


def main(board_path: Path, out: Path) -> None:
    board = json.loads(board_path.read_text(encoding="utf-8"))
    players = board["players"]
    # Cases par île, d'après le schéma de la carte.
    islands: dict[int, list[tuple[int, int]]] = {}
    sea: list[tuple[int, int]] = []
    for t in board["tiles"]:
        if t["kind"] == "sea":
            sea.append((t["x"], t["y"]))
        else:
            islands.setdefault(t["island"], []).append((t["x"], t["y"]))
    ids = sorted(islands)
    owner = {i: (n % players) + 1 if n != len(ids) - 1 else 0 for n, i in enumerate(ids)}  # la dernière reste neutre
    buildings, troops, extra = [], [], []
    for n, i in enumerate(ids):
        slots: list[str | None] = [None] * len(islands[i])
        if owner[i]:
            for s in range(len(slots)):
                slots[s] = BUILDINGS[(n + s) % 4] if (n + s) % 5 else None
            if len(slots) >= 3 and n == 1:
                slots[2] = "metropolis"
            troops.append([i, [owner[i], 1 + (n * 2) % 7]])
        buildings.append([i, slots])
        if n % 3 == 0:
            extra.append([i, 1 + n % 3])
    free_sea = [c for c in sea if len(sea) > 0]
    fleets = [[list(c), [(k % players) + 1, 1 + (k * 3) % 8]] for k, c in enumerate(free_sea[:: max(1, len(free_sea) // (players * 2 + 2))][: players * 2 + 2])]
    kraken = list(free_sea[len(free_sea) // 2]) if free_sea else None
    fleets = [f for f in fleets if f[0] != kraken]
    owned = [i for i in ids if owner[i]]
    state = {
        "action_cursor": 0, "action_order": [], "apollo_order": [], "battle": None, "bid_cursor": 0, "bids": {},
        "buildings": buildings, "creature_discard": [], "creature_draw": 12,
        "creature_track": ["fates", "siren", "giant"], "cycle": 7, "displaced": None,
        "extra_prosperity": extra, "figurines": [{"creature": "medusa", "player": 1, "island": owned[0]}] if owned else [],
        "fleets": fleets, "gods_hidden": 0, "gods_visible": ["ares", "zeus", "poseidon", "athena"],
        "island_owner": [[i, owner[i]] for i in ids], "kraken": kraken, "phase": "offerings",
        "players": [{"_": "PlayerState", "gold": 5 + 7 * p, "id": p, "philosophers": p % 4, "priests": p % 3}
                    for p in range(1, players + 1)],
        "troops": troops, "turn": {"_": "TurnState", "recruited": 0, "temple_discount_used": 0},
        "turn_order": list(range(1, players + 1)), "winners": [],
    }
    out.write_text(json.dumps(state), encoding="utf-8")
    print(f"{out} : {len(ids)} îles, {len(fleets)} flottes, Kraken en {kraken}")


if __name__ == "__main__":
    main(Path(sys.argv[1] if len(sys.argv) > 1 else "server/src/iraklia/maps/5p.json"),
         Path(sys.argv[2] if len(sys.argv) > 2 else "demo_state.json"))
