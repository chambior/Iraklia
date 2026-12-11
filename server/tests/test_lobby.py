import json
from typing import Any

import pytest

from iraklia._core import core, load_board
from iraklia.lobby import Lobby, LobbyError, Room


def bid(player: int, god: str, amount: int = 0) -> dict[str, Any]:
    return {"_": "PlaceBid", "player": player, "god": god, "amount": amount}


def full_room() -> Room:
    room = Room("salle", 5, seed=1)
    for name in "abcde":
        room.join(name)
    return room


def test_players_take_seats_in_order_and_get_a_token() -> None:
    room = Room("salle", 5)
    assert room.join("ana")[0] == 1 and room.join("bob")[0] == 2
    seat, token = room.join("cyd")
    assert seat == 3 and len(token) == 32
    assert room.names() == ["ana", "bob", "cyd", None, None]


def test_join_rules() -> None:
    room = Room("salle", 5)
    _, token = room.join("ana")
    with pytest.raises(LobbyError):
        room.join("ana")  # nom pris
    with pytest.raises(LobbyError):
        room.join("   ")
    with pytest.raises(LobbyError):
        room.join("x" * 25)
    assert room.join("", token) == (1, token)  # reconnexion avec le jeton
    with pytest.raises(LobbyError):
        room.join("", "mauvais")


def test_room_validation() -> None:
    for bad_id in ("", "a b", "x" * 33, "é"):
        with pytest.raises(LobbyError):
            Room(bad_id, 5)
    with pytest.raises(LobbyError):
        Room("ok", 1)  # pas de carte à 1 joueur
    with pytest.raises(LobbyError):
        Room("ok", 9)


def test_game_starts_when_full_and_not_before() -> None:
    room = Room("salle", 5, seed=1)
    room.join("a")
    with pytest.raises(LobbyError):
        room.start()
    for name in "bcde":
        room.join(name)
    events = room.start()
    assert room.started and events
    with pytest.raises(LobbyError):
        room.join("f")  # complet, et en cours
    with pytest.raises(LobbyError):
        room.start()


def test_a_started_game_still_accepts_reconnection() -> None:
    room = full_room()
    _, token = room.seats[2].name, room.seats[2].token  # type: ignore[union-attr]
    room.start()
    assert room.join("", token)[0] == 3


def test_actions_are_applied_for_the_right_player_only() -> None:
    room = full_room()
    with pytest.raises(LobbyError):
        room.act(1, {"_": "EndTurn", "player": 1})  # avant le début
    room.start()
    assert room.game is not None
    state = json.loads(room.game.snapshot())
    first, god = state["turn_order"][0], state["gods_visible"][0]
    other = first % 5 + 1
    with pytest.raises(LobbyError):
        room.act(other, bid(first, god, 1))  # usurpation
    events = room.act(first, bid(first, god, 1))
    assert events and events[0]["_"] == "BidPlaced"
    with pytest.raises(LobbyError):
        room.act(first, bid(first, "apollo"))  # ce n'est plus son tour (action illégale)


def test_malformed_actions_are_refused_without_a_crash() -> None:
    room = full_room()
    room.start()
    assert room.game is not None
    first = json.loads(room.game.snapshot())["turn_order"][0]
    for action in (
        {"_": "Teleport", "player": first},  # action inconnue
        {"_": "PlaceBid", "player": first, "god": "zeus", "amount": "beaucoup"},
        {"_": "PlaceBid", "player": first, "god": "zeus", "amount": 1, "extra": object()},
    ):
        with pytest.raises(LobbyError):
            room.act(first, action)


def test_lobby_reuses_rooms_and_limits_their_number() -> None:
    lobby = Lobby()
    assert lobby.room("x", 5) is lobby.room("x", 5)
    lobby.MAX_ROOMS = 2
    lobby.room("y", 5)
    with pytest.raises(LobbyError):
        lobby.room("z", 5)


def test_recorded_game_can_be_replayed_exactly() -> None:
    """Le journal (graine + actions acceptées) suffit à reconstruire la partie, dés compris."""
    log: list[dict[str, object]] = []
    room = Room("salle", 5, recorder=log.append)
    for name in ("a", "robot2", "c", "d", "e"):
        room.join(name)
    room.start()
    assert room.game is not None
    first = json.loads(room.game.snapshot())["turn_order"][0]
    with pytest.raises(LobbyError):
        room.act(first, {"_": "EndTurn", "player": first})  # refusé : hors phase d'actions
    room.act(first, bid(first, "zeus", 1))

    kinds = [e["kind"] for e in log]
    assert kinds == ["start", "rejected", "action"]
    assert log[0]["bots"] == [False, True, False, False, False]
    assert log[0]["rng"] == "pcg32"
    assert [e["seq"] for e in log] == [1, 2, 3]

    replay = core.new_game(load_board(5), int(str(log[0]["seed"])))
    for entry in log:
        if entry["kind"] == "action":
            replay.apply(json.dumps(entry["action"]))
    assert replay.snapshot() == room.game.snapshot()
