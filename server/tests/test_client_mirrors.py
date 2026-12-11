"""Les tables que le client C++ recopie du moteur (prix, créatures) ne doivent pas diverger."""

import re
from pathlib import Path

from iraklia import moves
from iraklia.cards import Creature
from iraklia.figurines import ISLAND_FIGURINES

SRC = Path(__file__).parents[2] / "client" / "src"


def _cpp_array(text: str, name: str) -> tuple[int, ...]:
    match = re.search(rf"{name}\{{([^}}]*)\}}", text)
    assert match, name
    return tuple(int(v) for v in match.group(1).split(","))


def test_recruit_prices_match_the_client() -> None:
    text = (SRC / "costs.hpp").read_text(encoding="utf-8")
    assert _cpp_array(text, "kFleetPrices") == moves.FLEET_PRICES
    assert _cpp_array(text, "kTroopPrices") == moves.TROOP_PRICES
    assert _cpp_array(text, "kPriestPrices") == moves.PRIEST_PRICES
    assert _cpp_array(text, "kPhilosopherPrices") == moves.PHILOSOPHER_PRICES
    assert f"kBuildCost = {moves.BUILD_COST};" in text


def test_creature_sheet_matches_the_engine() -> None:
    text = (SRC / "creature_info.hpp").read_text(encoding="utf-8")
    entries = re.findall(r'\{"(\w+)", "[^"]+", (true|false),', text)
    assert [e[0] for e in entries] == [c.value for c in Creature]
    flagged = {e[0] for e in entries if e[1] == "true"}
    assert flagged == {
        c.value for c in (*ISLAND_FIGURINES, Creature.KRAKEN)
    }  # le Kraken a aussi sa figurine
