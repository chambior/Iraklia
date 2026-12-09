import msgpack

from iraklia.cards import God
from iraklia.engine import EndTurn, PlaceBid
from iraklia.hub import Hub, Outgoing
from iraklia.protocol import (
    ActionMessage,
    Error,
    GetState,
    Join,
    Joined,
    LobbyMessage,
    Ping,
    Pong,
    Update,
    decode,
    encode,
)
from iraklia.serial import to_data


def only(out: list[Outgoing], conn: object) -> list[object]:
    return [o.message for o in out if o.conn == conn]


def seated_hub() -> tuple[Hub, dict[int, str]]:
    """Hub avec 5 joueurs dans le salon 'g' ; renvoie aussi les jetons par connexion."""
    hub = Hub()
    tokens: dict[int, str] = {}
    for conn in range(1, 6):
        out = hub.handle(conn, Join("g", f"joueur{conn}"))
        joined = only(out, conn)[0]
        assert isinstance(joined, Joined) and joined.seat == conn
        tokens[conn] = joined.token
    return hub, tokens


def test_ping_without_a_room() -> None:
    assert Hub().handle("a", Ping(3)) == [Outgoing("a", Pong(3))]


def test_actions_need_a_room() -> None:
    out = Hub().handle("a", ActionMessage(to_data(EndTurn(1))))
    assert isinstance(out[0].message, Error)
    assert isinstance(Hub().handle("a", GetState())[0].message, Error)


def test_lobby_updates_are_sent_to_the_other_players() -> None:
    hub = Hub()
    hub.handle(1, Join("g", "ana"))
    out = hub.handle(2, Join("g", "bob"))
    assert any(isinstance(m, Joined) for m in only(out, 2))
    lobby = only(out, 1)[0]
    assert isinstance(lobby, LobbyMessage) and lobby.seats[:2] == ("ana", "bob")
    assert not lobby.started


def test_fifth_player_starts_the_game_and_everyone_gets_their_own_view() -> None:
    hub, _ = seated_hub()
    out = hub.handle(99, Join("g", "intrus"))
    assert isinstance(out[0].message, Error)  # salon complet
    # La partie a démarré à la 5e arrivée : chaque joueur peut redemander son état.
    for conn in range(1, 6):
        state = only(hub.handle(conn, GetState()), conn)[0]
        assert isinstance(state, Update)
        golds = [p["gold"] for p in state.state["players"]]
        assert golds[conn - 1] is not None
        assert [g for i, g in enumerate(golds) if i != conn - 1] == [None] * 4


def test_actions_are_broadcast_and_impersonation_is_refused() -> None:
    hub, _ = seated_hub()
    state = hub._sessions[1].room.state  # noqa: SLF001
    assert state is not None
    first = state.turn_order[0]
    god = state.gods_visible[0]
    other = first % 5 + 1
    out = hub.handle(other, ActionMessage(to_data(PlaceBid(first, god, 1))))
    assert isinstance(out[0].message, Error)  # usurpation
    out = hub.handle(first, ActionMessage(to_data(PlaceBid(first, god, 1))))
    assert sorted(int(str(o.conn)) for o in out) == [1, 2, 3, 4, 5]
    updates = [o.message for o in out]
    assert all(isinstance(u, Update) and u.events[0]["_"] == "BidPlaced" for u in updates)
    bad = hub.handle(first, ActionMessage(to_data(PlaceBid(first, God.APOLLO))))
    assert isinstance(bad[0].message, Error)  # hors tour


def test_malformed_action_gives_an_error_not_a_crash() -> None:
    hub, _ = seated_hub()
    out = hub.handle(1, ActionMessage({"_": "PlaceBid", "player": "x"}))
    assert isinstance(out[0].message, Error)


def test_reconnect_with_token_restores_the_seat() -> None:
    hub, tokens = seated_hub()
    hub.disconnect(3)
    out = hub.handle(30, Join("g", token=tokens[3]))
    joined = only(out, 30)[0]
    assert isinstance(joined, Joined) and joined.seat == 3 and joined.started
    assert isinstance(only(out, 30)[1], Update)
    assert isinstance(hub.handle(30, GetState())[0].message, Update)
    assert isinstance(hub.handle(31, Join("g", token="faux"))[0].message, Error)


def test_a_newer_connection_replaces_the_old_one_for_a_seat() -> None:
    hub, tokens = seated_hub()
    hub.handle(30, Join("g", token=tokens[3]))
    state = hub._sessions[30].room.state  # noqa: SLF001
    assert state is not None
    first = state.turn_order[0]
    conn = 30 if first == 3 else first  # la connexion 3 a été remplacée par la 30
    out = hub.handle(conn, ActionMessage(to_data(PlaceBid(first, state.gods_visible[0], 1))))
    assert 3 not in [o.conn for o in out] and 30 in [o.conn for o in out]


def test_join_twice_is_refused() -> None:
    hub = Hub()
    hub.handle(1, Join("g", "ana"))
    assert isinstance(hub.handle(1, Join("h", "ana"))[0].message, Error)


def test_new_messages_roundtrip_on_the_wire() -> None:
    for msg in (
        Join("salle", "ana", 5, "tok"),
        Join("salle", "ana"),
        Joined("salle", 2, "tok", ("ana", None), False),
        LobbyMessage("salle", ("ana", "bob"), True),
        ActionMessage({"_": "EndTurn", "player": 1, "apollo_island": None}),
        GetState(),
        Update(({"_": "TurnEnded", "player": 1},), {"cycle": 1}),
    ):
        assert decode(encode(msg)) == msg
    assert msgpack.unpackb(encode(GetState()), raw=False) == {"v": 1, "type": "get_state"}


def test_client_style_fleet_and_troop_moves_work_over_the_hub() -> None:
    """Les actions telles que le client les construit (JSON) sont acceptées et appliquées."""
    from dataclasses import replace

    from iraklia.hexgrid import Hex
    from iraklia.state import Phase, TurnState

    hub, _ = seated_hub()
    room = hub._sessions[5].room  # noqa: SLF001
    assert room.state is not None
    state = room.state
    me = 5
    origin = next(pos for pos, (owner, _) in state.fleets.items() if owner == me)
    target = next(n for n in origin.neighbors() if n in state.board.sea and n not in state.fleets)
    room.state = replace(
        state,
        phase=Phase.ACTIONS,
        action_order=((me, God.POSEIDON), (1, God.APOLLO)),
        action_cursor=0,
        turn=TurnState(),
    )
    move = {
        "_": "MoveFleets",
        "player": me,
        "origin": [origin.x, origin.y],
        "count": 1,
        "steps": [{"_": "FleetStep", "to": [target.x, target.y], "pickup": 0, "drop": 0}],
    }
    out = hub.handle(5, ActionMessage(move))
    assert all(isinstance(o.message, Update) for o in out), [o.message for o in out]
    assert room.state.fleets[Hex(target.x, target.y)] == (me, 1)
    assert origin not in room.state.fleets
    assert room.state.player(me).gold == state.player(me).gold - 1  # 1 PO

    # Un chemin de plusieurs cases, comme les clics du client.
    far = next(n for n in target.neighbors() if n in state.board.sea and n != origin)
    again = {
        **move,
        "origin": [target.x, target.y],
        "steps": [{"_": "FleetStep", "to": [far.x, far.y], "pickup": 0, "drop": 0}],
    }
    out = hub.handle(5, ActionMessage(again))
    assert all(isinstance(o.message, Update) for o in out), [o.message for o in out]
