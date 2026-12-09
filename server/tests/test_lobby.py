import random

import pytest

from iraklia.cards import God
from iraklia.engine import EndTurn, PlaceBid
from iraklia.lobby import Lobby, LobbyError, Room


def full_room() -> Room:
    room = Room("salle", 5, random.Random(1))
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
        Room("ok", 2)  # pas de carte à 2 joueurs
    with pytest.raises(LobbyError):
        Room("ok", 9)


def test_game_starts_when_full_and_not_before() -> None:
    room = Room("salle", 5, random.Random(1))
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
        room.act(1, EndTurn(1))  # avant le début
    room.start()
    assert room.state is not None
    first = room.state.turn_order[0]
    other = first % 5 + 1
    with pytest.raises(LobbyError):
        room.act(other, PlaceBid(first, room.state.gods_visible[0], 1))  # usurpation
    events = room.act(first, PlaceBid(first, room.state.gods_visible[0], 1))
    assert events
    with pytest.raises(LobbyError):
        room.act(first, PlaceBid(first, God.APOLLO))  # ce n'est plus son tour (action illégale)


def test_lobby_reuses_rooms_and_limits_their_number() -> None:
    lobby = Lobby()
    assert lobby.room("x", 5) is lobby.room("x", 5)
    lobby.MAX_ROOMS = 2
    lobby.room("y", 5)
    with pytest.raises(LobbyError):
        lobby.room("z", 5)
