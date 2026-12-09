"""Évènements produits par le moteur (ce que les clients voient arriver)."""

from __future__ import annotations

from dataclasses import dataclass

from .cards import Building, Creature, God
from .hexgrid import Hex


@dataclass(frozen=True)
class CycleStarted:
    cycle: int
    turn_order: tuple[int, ...]
    gods: tuple[God, ...]  # dieux visibles, dans l'ordre de la piste
    creatures: tuple[Creature | None, ...]  # cases de la piste (4, 3, 2 PO)


@dataclass(frozen=True)
class IncomeReceived:
    player: int
    amount: int


@dataclass(frozen=True)
class BidPlaced:
    player: int
    god: God
    amount: int


@dataclass(frozen=True)
class BidDisplaced:
    player: int  # doit immédiatement miser sur un autre dieu
    god: God


@dataclass(frozen=True)
class OfferingsPaid:
    payments: tuple[tuple[int, int], ...]  # (joueur, PO payés)


@dataclass(frozen=True)
class ActionsStarted:
    order: tuple[tuple[int, God], ...]  # (joueur, dieu) dans l'ordre d'action


@dataclass(frozen=True)
class ApolloIncome:
    player: int
    amount: int
    prosperity_island: int | None  # île bénie (premier joueur d'Apollon du cycle)


@dataclass(frozen=True)
class TurnEnded:
    player: int


@dataclass(frozen=True)
class Recruited:
    player: int
    unit: str  # "fleet", "troop", "priest" ou "philosopher"
    count: int
    cost: int


@dataclass(frozen=True)
class Built:
    player: int
    island: int
    slot: int
    building: Building
    cost: int


@dataclass(frozen=True)
class MetropolisCreated:
    player: int
    island: int


@dataclass(frozen=True)
class FleetsMoved:
    player: int
    origin: Hex
    path: tuple[Hex, ...]  # cases traversées, arrivée comprise


@dataclass(frozen=True)
class TroopsMoved:
    player: int
    origin: int
    destination: int
    count: int


@dataclass(frozen=True)
class IslandCaptured:
    player: int
    island: int  # prise sans combat (aucune troupe adverse)


@dataclass(frozen=True)
class BattleStarted:
    kind: str  # "sea" ou "land"
    where: Hex | int
    attacker: int
    attackers: int
    defender: int


@dataclass(frozen=True)
class AssaultResolved:
    kind: str
    where: Hex | int
    attacker_roll: int
    defender_roll: int
    defense_bonus: int
    attackers_left: int
    defenders_left: int
    # Pour l'affichage : camps et effectifs avant l'assaut (total = dé + effectif + bonus).
    attacker: int = 0
    defender: int = 0
    attackers_before: int = 0
    defenders_before: int = 0


@dataclass(frozen=True)
class RetreatOffered:
    player: int
    options: tuple[Hex | int, ...]


@dataclass(frozen=True)
class Retreated:
    player: int
    to: Hex | int


@dataclass(frozen=True)
class BattleEnded:
    kind: str
    where: Hex | int
    winner: int | None  # None : les deux camps ont été anéantis
    how: str  # "elimination" ou "retreat"


@dataclass(frozen=True)
class CreatureBought:
    player: int
    creature: Creature
    slot: int
    cost: int


@dataclass(frozen=True)
class CreatureEffect:
    """Trace lisible de l'effet d'une créature (cible, montant...)."""

    player: int
    creature: Creature
    detail: str


@dataclass(frozen=True)
class TrackReplaced:
    player: int
    slot: int
    discarded: Creature
    drawn: Creature | None


@dataclass(frozen=True)
class GameWon:
    winners: tuple[int, ...]


Event = (
    CycleStarted
    | IncomeReceived
    | BidPlaced
    | BidDisplaced
    | OfferingsPaid
    | ActionsStarted
    | ApolloIncome
    | TurnEnded
    | Recruited
    | Built
    | MetropolisCreated
    | FleetsMoved
    | TroopsMoved
    | IslandCaptured
    | BattleStarted
    | AssaultResolved
    | RetreatOffered
    | Retreated
    | BattleEnded
    | CreatureBought
    | CreatureEffect
    | TrackReplaced
    | GameWon
)
