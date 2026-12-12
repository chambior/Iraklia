"""Règles d'une partie (variantes) : choisies à la création du salon, notées au journal."""

import json
from typing import Any

import pytest

from iraklia._core import core
from iraklia.hub import Hub
from iraklia.lobby import LEGACY_RULES, Lobby, LobbyError, Room, normalize_rules
from iraklia.protocol import Error, Join, Joined, LobbyMessage, decode, encode

OFFICIAL = json.loads(core.rules())


def test_official_rules_by_default_and_variants_are_completed() -> None:
    assert OFFICIAL["bid_cap"] == 0  # règle officielle : pas de plafond de mise
    assert Room("salle", 2).rules == OFFICIAL
    room = Room("salle", 2, rules={"bid_cap": 20, "fleet_pickup": False})
    assert room.rules == {**OFFICIAL, "bid_cap": 20, "fleet_pickup": False}
    assert normalize_rules(LEGACY_RULES)["bid_cap"] == 20


@pytest.mark.parametrize(
    "rules", [{"dragons": True}, {"bid_cap": 300}, {"bid_cap": "20"}, {"version": "0.9"}, [1]]
)
def test_invalid_rules_are_refused(rules: Any) -> None:
    with pytest.raises(LobbyError, match="règles invalides"):
        Room("salle", 2, rules=rules)


def test_the_room_creator_chooses_the_rules_and_the_others_see_them() -> None:
    hub = Hub(Lobby())
    out = hub.handle(1, Join("g", "ana", 2, None, {"bid_cap": 25}))
    joined = out[0].message
    assert isinstance(joined, Joined) and joined.rules is not None
    assert joined.rules["bid_cap"] == 25
    # le second joueur demande d'autres règles : le salon garde les siennes
    out = hub.handle(2, Join("g", "bob", 2, None, {"bid_cap": 10}))
    second = [o.message for o in out if o.conn == 2][0]
    assert isinstance(second, Joined) and second.rules is not None and second.rules["bid_cap"] == 25
    lobby = [o.message for o in out if o.conn == 1 and isinstance(o.message, LobbyMessage)]
    assert lobby and lobby[0].rules is not None and lobby[0].rules["bid_cap"] == 25


def test_invalid_rules_from_a_client_are_an_error_not_a_room() -> None:
    hub = Hub(Lobby())
    out = hub.handle(1, Join("g", "ana", 2, None, {"bid_cap": -3}))
    assert isinstance(out[0].message, Error)
    assert "g" not in hub.lobby.rooms


def test_rules_travel_in_the_protocol() -> None:
    join = Join("g", "ana", 3, None, {"bid_cap": 20})
    assert decode(encode(join)) == join
    assert decode(encode(Join("g", "ana"))) == Join("g", "ana")  # sans règles : celles du salon
    joined = Joined("g", 1, "t", ("ana", None), False, OFFICIAL)
    assert decode(encode(joined)) == joined
    lobby = LobbyMessage("g", ("ana", None), False, OFFICIAL)
    assert decode(encode(lobby)) == lobby


def test_rules_are_logged_and_a_room_resumes_with_them() -> None:
    log: list[dict[str, Any]] = []
    room = Room("salle", 2, recorder=log.append, rules={"chimera_reshuffle": False})
    room.join("a")
    room.join("b")
    room.start()
    start = next(e for e in log if e["kind"] == "start")
    assert start["rules"] == room.rules
    assert all(e["rules"] == room.rules for e in log if e["kind"] == "join")
    again = Room.restore(log, recorder=None)
    assert again is not None and again.rules == room.rules


def test_a_log_from_before_the_rules_resumes_with_the_rules_of_1_0_2() -> None:
    log: list[dict[str, Any]] = []
    room = Room("salle", 2, recorder=log.append, rules=LEGACY_RULES)
    room.join("a")
    room.join("b")
    room.start()
    for entry in log:  # journal écrit par un serveur 1.0.2 : pas de règles
        entry.pop("rules", None)
    again = Room.restore(log, recorder=None)
    assert again is not None and again.rules == normalize_rules(LEGACY_RULES)
    assert again.rules["bid_cap"] == 20 and not again.rules["figurines_until_first_turn"]
