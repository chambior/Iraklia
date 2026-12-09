import random


class Dice(random.Random):
    """Générateur dont `choice` rend des valeurs imposées (attaquant, défenseur, attaquant, ...)."""

    def __init__(self, *rolls: int) -> None:
        super().__init__(0)
        self._rolls = list(rolls)

    def choice(self, seq):  # type: ignore[no-untyped-def]
        return self._rolls.pop(0) if self._rolls else 0
