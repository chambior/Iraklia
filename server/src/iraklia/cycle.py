"""Briques d'un cycle : piste des créatures, ordre des dieux, revenus. Fonctions pures.

Le hasard est injecté (`random.Random`) : à graine égale, le résultat est identique.
"""

from __future__ import annotations

import random
from collections.abc import Sequence
from dataclasses import replace
from typing import TypeVar

from .cards import CREATURE_SLOT_COSTS, MAIN_GODS, Creature, God
from .state import GameState

T = TypeVar("T")


def shuffled(items: Sequence[T], rng: random.Random) -> tuple[T, ...]:
    return tuple(rng.sample(list(items), len(items)))


def income(state: GameState, player: int) -> int:
    """Revenu d'un joueur : prospérité de ses îles + cases de commerce maritime avec flotte."""
    islands = sum(
        state.board.islands[i].horns + state.extra_prosperity.get(i, 0)
        for i, owner in state.island_owner.items()
        if owner == player
    )
    sea = sum(
        1
        for pos, (owner, _) in state.fleets.items()
        if owner == player and pos in state.board.horns_at_sea
    )
    return islands + sea


def refresh_creatures(state: GameState, rng: random.Random) -> GameState:
    """Met à jour la piste au début du cycle `state.cycle` (déjà incrémenté).

    La piste « grandit » : 1 case active au 1er cycle (4 PO), 2 au 2e (4 et 3 PO), 3 ensuite.
    Sur les cases actives : on défausse la carte de la case la moins chère si elle n'a pas servi,
    on tasse les autres vers la droite (les cartes prises laissent des trous), puis on complète
    depuis la pioche (remélangée avec la défausse quand elle est vide).
    """
    active = min(state.cycle, len(CREATURE_SLOT_COSTS))
    slots = list(state.creature_track)
    draw = list(state.creature_draw)
    discard = list(state.creature_discard)

    if slots[active - 1] is not None:
        discard.append(slots[active - 1])  # type: ignore[arg-type]
        slots[active - 1] = None
    kept = [c for c in slots[:active] if c is not None]
    padding: list[Creature | None] = [None] * (active - len(kept))
    slots[:active] = [*padding, *kept]

    for i in range(active):
        if slots[i] is not None:
            continue
        if not draw:
            draw, discard = list(shuffled(discard, rng)), []
        if draw:
            slots[i] = draw.pop(0)
    return replace(
        state,
        creature_track=tuple(slots),
        creature_draw=tuple(draw),
        creature_discard=tuple(discard),
    )


def arrange_gods(
    cycle: int,
    players: int,
    previous_visible: tuple[God, ...],
    previous_hidden: tuple[God, ...],
    rng: random.Random,
) -> tuple[tuple[God, ...], tuple[God, ...]]:
    """Dieux visibles (dans l'ordre de la piste) et dieux face cachée pour ce cycle."""
    if players >= 5:
        return shuffled(MAIN_GODS, rng), ()
    if players in (2, 4):  # le jeu à 2 joueurs se joue comme à 4 (livret p. 6)
        if not previous_hidden:
            order = shuffled(MAIN_GODS, rng)
            return order[:3], order[3:]
        first = previous_hidden[0]  # le dieu caché ouvre le cycle suivant
        rest = shuffled([g for g in MAIN_GODS if g != first], rng)
        return (first, *rest[:2]), rest[2:]
    if players == 3:
        if cycle % 2 == 1:  # nouvelle paire tirée au sort tous les deux cycles
            order = shuffled(MAIN_GODS, rng)
            return order[:2], order[2:]
        return previous_hidden, previous_visible
    raise NotImplementedError(f"{players} joueurs : pas encore géré")
