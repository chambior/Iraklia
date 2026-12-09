"""État d'une partie. Structures de données uniquement : aucune règle ici.

Les états sont traités comme immuables : on ne modifie jamais un état, on en produit un nouveau
(`dataclasses.replace`). Les dictionnaires ne doivent pas être mutés après construction.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from enum import StrEnum

from .board import Board
from .cards import Creature, God
from .hexgrid import Hex
from .slots import Slots


class Phase(StrEnum):
    OFFERINGS = "offerings"
    ACTIONS = "actions"
    FINISHED = "finished"


@dataclass(frozen=True)
class PlayerState:
    id: int
    gold: int
    priests: int = 0
    philosophers: int = 0


@dataclass(frozen=True)
class Figurine:
    """Créature à figurine posée sur une île ; sa carte reste en jeu tant que la figurine y est."""

    creature: Creature
    player: int
    island: int


@dataclass(frozen=True)
class Bid:
    player: int
    amount: int


@dataclass(frozen=True)
class Battle:
    """Combat engagé, en attente de résolution.

    Sur mer, `where` est la case de mer ; sur terre, c'est l'identifiant de l'île. Les unités
    de l'attaquant (`attackers`) ne sont pas encore posées : le défenseur tient toujours la case.
    """

    kind: str  # "sea" ou "land"
    where: Hex | int
    attacker: int
    attackers: int
    defender: int
    deciding: int | None = None  # joueur qui doit choisir : battre en retraite ou tenir bon


@dataclass(frozen=True)
class TurnState:
    """Compteurs du tour d'actions en cours (remis à zéro à chaque changement de joueur)."""

    recruited: int = 0  # unités du dieu recrutées ce tour (le prix augmente à chaque unité)
    temple_discount_used: int = 0  # réductions de Temple déjà consommées ce tour


@dataclass(frozen=True)
class GameState:
    board: Board
    players: tuple[PlayerState, ...]  # index = id - 1
    island_owner: dict[int, int]  # île -> joueur (0 = neutre)
    buildings: dict[int, Slots]  # île -> emplacements (None = libre)
    extra_prosperity: dict[int, int]  # marqueurs ajoutés par Apollon
    fleets: dict[Hex, tuple[int, int]]  # case de mer -> (joueur, nombre)
    troops: dict[int, tuple[int, int]]  # île -> (joueur, nombre)

    cycle: int
    phase: Phase
    turn_order: tuple[int, ...]  # ordre des offrandes du cycle
    creature_track: tuple[Creature | None, ...]  # 3 cases : 4, 3, 2 PO
    creature_draw: tuple[Creature, ...]
    creature_discard: tuple[Creature, ...]
    gods_visible: tuple[God, ...]  # dieux « principaux » en jeu, dans l'ordre de la piste
    gods_hidden: tuple[God, ...]  # face cachée (3 et 4 joueurs)

    bids: dict[God, Bid] = field(default_factory=dict)  # offrandes courantes (hors Apollon)
    apollo_order: tuple[int, ...] = ()  # joueurs ayant pris Apollon, dans l'ordre
    bid_cursor: int = 0  # prochain joueur de turn_order à miser
    displaced: tuple[int, God, int] | None = None  # (joueur délogé, dieu perdu, sa mise)
    action_order: tuple[tuple[int, God], ...] = ()
    action_cursor: int = 0
    turn: TurnState = field(default_factory=TurnState)
    battle: Battle | None = None
    figurines: tuple[Figurine, ...] = ()
    kraken: Hex | None = None  # case de mer interdite aux flottes
    winners: tuple[int, ...] = ()

    def player(self, player_id: int) -> PlayerState:
        return self.players[player_id - 1]

    @property
    def player_count(self) -> int:
        return len(self.players)
