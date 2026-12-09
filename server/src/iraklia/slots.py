"""Emplacements de bâtiments d'une île.

Une île a un emplacement par case, numérotés à partir de 0. Les emplacements 0 et 1 sont ceux que
la Métropole écrase (seul l'emplacement 0 sur une île d'une case). Une Métropole est mémorisée dans
l'emplacement 0 ; l'emplacement 1 reste alors bloqué.
"""

from __future__ import annotations

from .cards import Building

Slots = tuple[Building | None, ...]


def empty_slots(size: int) -> Slots:
    return (None,) * size


def is_blocked(slots: Slots, slot: int) -> bool:
    """L'emplacement 1 est pris par la Métropole qui occupe aussi l'emplacement 0."""
    return slot == 1 and len(slots) >= 2 and slots[0] is Building.METROPOLIS


def is_free(slots: Slots, slot: int) -> bool:
    return 0 <= slot < len(slots) and slots[slot] is None and not is_blocked(slots, slot)


def has_metropolis(slots: Slots) -> bool:
    return Building.METROPOLIS in slots


def with_metropolis(slots: Slots) -> Slots:
    """Place une Métropole : elle écrase les emplacements 0 et 1 (ce qui s'y trouvait disparaît)."""
    result = list(slots)
    result[0] = Building.METROPOLIS
    if len(result) >= 2:
        result[1] = None
    return tuple(result)


def with_building(slots: Slots, slot: int, building: Building) -> Slots:
    result = list(slots)
    result[slot] = building
    return tuple(result)


def without(slots: Slots, slot: int) -> Slots:
    result = list(slots)
    result[slot] = None
    return tuple(result)


def count(slots: Slots, building: Building) -> int:
    return sum(1 for b in slots if b is building)
