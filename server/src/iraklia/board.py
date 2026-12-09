"""Plateau de jeu : données immuables chargées depuis un fichier de carte JSON (format v1)."""

from __future__ import annotations

import json
from dataclasses import dataclass
from importlib import resources
from typing import Any

from .hexgrid import Hex


class MapError(Exception):
    """Carte absente ou invalide."""


@dataclass(frozen=True)
class Island:
    id: int
    tiles: tuple[Hex, ...]
    horns: int  # cornes d'abondance (revenu)
    owner: int  # joueur de départ, 0 si neutre

    @property
    def size(self) -> int:
        return len(self.tiles)


@dataclass(frozen=True)
class Board:
    players: int
    sea: frozenset[Hex]
    horns_at_sea: frozenset[Hex]
    land: dict[Hex, int]  # case de terre -> id d'île
    islands: dict[int, Island]
    fleets: tuple[tuple[int, Hex], ...]  # (joueur, position) au départ
    armies: tuple[tuple[int, int], ...]  # (joueur, île) au départ

    def is_sea(self, h: Hex) -> bool:
        return h in self.sea

    def island_at(self, h: Hex) -> Island | None:
        island_id = self.land.get(h)
        return None if island_id is None else self.islands[island_id]

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> Board:
        try:
            if data["version"] != 1:
                raise MapError(f"version de carte non supportée : {data['version']!r}")
            sea: set[Hex] = set()
            horns: set[Hex] = set()
            land: dict[Hex, int] = {}
            for t in data["tiles"]:
                pos = Hex(t["x"], t["y"])
                if pos in sea or pos in land:
                    raise MapError(f"case dupliquée : {pos}")
                if t["kind"] == "sea":
                    sea.add(pos)
                    if t.get("horn"):
                        horns.add(pos)
                elif t["kind"] == "land":
                    land[pos] = t["island"]
                else:
                    raise MapError(f"type de case inconnu : {t['kind']!r}")
            islands = {
                i["id"]: Island(
                    i["id"], tuple(Hex(x, y) for x, y in i["tiles"]), i["horns"], i["owner"]
                )
                for i in data["islands"]
            }
            for pos, island_id in land.items():
                if island_id not in islands or pos not in islands[island_id].tiles:
                    raise MapError(f"case de terre {pos} non reliée à l'île {island_id}")
            fleets = tuple((f["player"], Hex(f["x"], f["y"])) for f in data["fleets"])
            if any(pos not in sea for _, pos in fleets):
                raise MapError("flotte hors de la mer")
            armies = tuple((a["player"], a["island"]) for a in data["armies"])
            if any(island not in islands for _, island in armies):
                raise MapError("armée sur une île inconnue")
            return cls(
                data["players"], frozenset(sea), frozenset(horns), land, islands, fleets, armies
            )
        except (KeyError, TypeError, ValueError) as exc:
            raise MapError(f"carte mal formée : {exc!r}") from exc


def available_maps() -> list[int]:
    """Nombres de joueurs pour lesquels une carte existe."""
    names = (p.name for p in resources.files("iraklia.maps").iterdir())
    return sorted(int(n[:-6]) for n in names if n.endswith("p.json") and n[:-6].isdigit())


def load_map_dict(players: int) -> dict[str, Any]:
    path = resources.files("iraklia.maps") / f"{players}p.json"
    if not path.is_file():
        raise MapError(f"pas de carte pour {players} joueurs")
    data: dict[str, Any] = json.loads(path.read_text(encoding="utf-8"))
    return data


def load_map(players: int) -> Board:
    return Board.from_dict(load_map_dict(players))
