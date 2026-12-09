"""Éléments de jeu énumérés : dieux, bâtiments, créatures (jeu de base)."""

from __future__ import annotations

from enum import StrEnum


class God(StrEnum):
    APOLLO = "apollo"
    POSEIDON = "poseidon"
    ARES = "ares"
    ZEUS = "zeus"
    ATHENA = "athena"


# Les 4 dieux « principaux » (ceux qu'on mélange sur la piste). Apollon a une place fixe.
MAIN_GODS: tuple[God, ...] = (God.POSEIDON, God.ARES, God.ZEUS, God.ATHENA)


class Building(StrEnum):
    PORT = "port"
    FORTRESS = "fortress"
    TEMPLE = "temple"
    UNIVERSITY = "university"
    METROPOLIS = "metropolis"


class Creature(StrEnum):
    SIREN = "siren"
    PEGASUS = "pegasus"
    GIANT = "giant"
    CHIMERA = "chimera"
    CYCLOPS = "cyclops"
    SPHINX = "sphinx"
    SYLPH = "sylph"
    MINOTAUR = "minotaur"
    GRIFFIN = "griffin"
    MEDUSA = "medusa"
    CHIRON = "chiron"
    HARPY = "harpy"
    POLYPHEMUS = "polyphemus"
    FATES = "fates"  # les Grées
    SATYR = "satyr"
    DRYAD = "dryad"
    KRAKEN = "kraken"


ALL_CREATURES: tuple[Creature, ...] = tuple(Creature)
CREATURE_SLOT_COSTS: tuple[int, int, int] = (4, 3, 2)  # coût (PO) de chaque case de la piste
STARTING_GOLD = 5
