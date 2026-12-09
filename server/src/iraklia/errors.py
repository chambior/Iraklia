"""Erreurs du moteur."""

from __future__ import annotations


class IllegalAction(Exception):
    """L'action n'est pas permise dans l'état courant."""


def require(condition: bool, message: str) -> None:
    if not condition:
        raise IllegalAction(message)
