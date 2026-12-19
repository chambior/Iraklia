import json
from typing import Any

import msgpack

from iraklia._core import core, load_board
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
    SetColor,
    Undo,
    Update,
    decode,
    encode,
)


def bid(player: int, god: str, amount: int = 0) -> dict[str, Any]:
    return {"_": "PlaceBid", "player": player, "god": god, "amount": amount}


def snapshot_of(hub: Hub, conn: int) -> dict[str, Any]:
    game = hub._sessions[conn].room.game  # noqa: SLF001
    assert game is not None
    data: dict[str, Any] = json.loads(game.snapshot())
    return data


def only(out: list[Outgoing], conn: object) -> list[object]:
    return [o.message for o in out if o.conn == conn]


def seated_hub() -> tuple[Hub, dict[int, str]]:
    """Hub with 5 players in lobby 'g'; also returns the tokens per connection."""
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
    out = Hub().handle("a", ActionMessage({"_": "EndTurn", "player": 1}))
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
    assert isinstance(out[0].message, Error)  # lobby full
    # The game started on the 5th arrival: each player can ask for their state again.
    for conn in range(1, 6):
        state = only(hub.handle(conn, GetState()), conn)[0]
        assert isinstance(state, Update)
        golds = [p["gold"] for p in state.state["players"]]
        assert golds[conn - 1] is not None
        assert [g for i, g in enumerate(golds) if i != conn - 1] == [None] * 4


def test_actions_are_broadcast_and_impersonation_is_refused() -> None:
    hub, _ = seated_hub()
    state = snapshot_of(hub, 1)
    first = state["turn_order"][0]
    god = state["gods_visible"][0]
    other = first % 5 + 1
    out = hub.handle(other, ActionMessage(bid(first, god, 1)))
    assert out[0].message == Error("cette action ne vous appartient pas", "lobby.not_your_action")
    out = hub.handle(first, ActionMessage(bid(first, god, 1)))
    assert sorted(int(str(o.conn)) for o in out) == [1, 2, 3, 4, 5]
    updates = [o.message for o in out]
    assert all(isinstance(u, Update) and u.events[0]["_"] == "BidPlaced" for u in updates)
    bad = hub.handle(first, ActionMessage(bid(first, "apollo")))
    assert isinstance(bad[0].message, Error)  # out of turn: the core's code
    assert bad[0].message.code == "engine.wrong_player" and bad[0].message.args is None
    assert bad[0].message.reason == "action refusée : ce n'est pas à ce joueur de jouer"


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
    state = snapshot_of(hub, 30)
    first = state["turn_order"][0]
    conn = 30 if first == 3 else first  # connection 3 was replaced by 30
    out = hub.handle(conn, ActionMessage(bid(first, state["gods_visible"][0], 1)))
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
        LobbyMessage("salle", ("ana", "bob"), True, None, (True, False)),
        ActionMessage({"_": "EndTurn", "player": 1, "apollo_island": None}),
        GetState(),
        Undo(),
        Undo(all=True),
        Update(({"_": "TurnEnded", "player": 1},), {"cycle": 1}),
    ):
        assert decode(encode(msg)) == msg
    assert msgpack.unpackb(encode(GetState()), raw=False) == {"v": 1, "type": "get_state"}


def test_everyone_learns_who_is_online_on_arrival_disconnect_and_return() -> None:
    """Visible disconnection (1.0.5): every arrival, departure or return sends the whole lobby
    the per-seat `online` list."""
    hub = Hub()
    out = hub.handle(1, Join("g", "ana", 2))
    lobby = only(out, 1)[-1]
    assert isinstance(lobby, LobbyMessage) and lobby.online == (
        True,
        False,
    )  # the newcomer knows too
    out = hub.handle(2, Join("g", "bob", 2))
    for conn in (1, 2):
        lobbies = [m for m in only(out, conn) if isinstance(m, LobbyMessage)]
        assert lobbies and lobbies[-1].online == (True, True)
    token = next(m for m in only(out, 2) if isinstance(m, Joined)).token

    gone = hub.disconnect(2)
    assert [o.conn for o in gone] == [1]
    assert isinstance(gone[0].message, LobbyMessage) and gone[0].message.online == (True, False)
    assert hub.disconnect(2) == []  # already gone: nothing to say

    back = hub.handle(20, Join("g", token=token))
    assert isinstance(only(back, 20)[0], Joined) and isinstance(only(back, 20)[1], Update)
    for conn in (1, 20):
        lobbies = [m for m in only(back, conn) if isinstance(m, LobbyMessage)]
        assert lobbies and lobbies[-1].online == (True, True)


def test_undo_is_broadcast_to_everyone_and_refused_to_the_others() -> None:
    """Turn undo: everyone gets the restored state and the TurnRewound event."""
    hub, _ = seated_hub()
    state = snapshot_of(hub, 1)
    first, god = state["turn_order"][0], state["gods_visible"][0]
    hub.handle(first, ActionMessage(bid(first, god, 1)))
    while snapshot_of(hub, 1)["phase"] == "offerings":
        current = hub._sessions[1].room.game.current_player  # type: ignore[union-attr]  # noqa: SLF001
        hub.handle(current, ActionMessage(bid(current, "apollo")))
    room = hub._sessions[1].room  # noqa: SLF001
    assert room.game is not None and room.game.current_player == first
    before = room.game.snapshot()
    move = next(
        a
        for a in json.loads(room.game.legal_actions())
        if a["_"] in ("RecruitTroops", "RecruitFleets", "RecruitPriests", "RecruitPhilosophers")
    )
    played = hub.handle(first, ActionMessage(move))
    assert all(isinstance(o.message, Update) and o.message.state["undo"] == 1 for o in played)

    other = first % 5 + 1
    refused = hub.handle(other, Undo())
    assert [o.conn for o in refused] == [other] and isinstance(refused[0].message, Error)

    out = hub.handle(first, Undo())
    assert sorted(int(str(o.conn)) for o in out) == [1, 2, 3, 4, 5]
    for o in out:
        assert isinstance(o.message, Update)
        assert o.message.events[0]["_"] == "TurnRewound"
        assert o.message.events[0]["player"] == first and o.message.events[0]["undone"] == 1
        assert o.message.state["undo"] == 0
    assert room.game.snapshot() == before
    nothing = hub.handle(first, Undo(all=True))
    assert isinstance(nothing[0].message, Error)  # nothing to undo


def test_client_style_fleet_and_troop_moves_work_over_the_hub() -> None:
    """Actions as the client builds them (JSON) are accepted and applied."""
    hub, _ = seated_hub()
    room = hub._sessions[5].room  # noqa: SLF001
    me = 5
    position = snapshot_of(hub, me)
    position.update(  # it is player 5's turn to play Poseidon
        phase="actions",
        action_order=[[me, "poseidon"], [1, "apollo"]],
        action_cursor=0,
        turn=[0, 0],
        bids=[],
    )
    room.game = core.state_from_snapshot(load_board(5), json.dumps(position), 1)
    gold = position["players"][me - 1][0]
    fleets = {(x, y): (owner, n) for x, y, owner, n in position["fleets"]}
    origin = next(pos for pos, (owner, _) in fleets.items() if owner == me)
    sea = {tuple(cell) for cell in load_map_cells()}
    target = next(n for n in _neighbors(origin) if n in sea and n not in fleets)

    move = {
        "_": "MoveFleets",
        "player": me,
        "origin": list(origin),
        "count": 1,
        "steps": [{"_": "FleetStep", "to": list(target), "pickup": 0, "drop": 0}],
    }
    out = hub.handle(5, ActionMessage(move))
    assert all(isinstance(o.message, Update) for o in out), [o.message for o in out]
    after = snapshot_of(hub, me)
    assert [*target, me, 1] in after["fleets"]
    assert not any(f[:2] == list(origin) for f in after["fleets"])
    assert after["players"][me - 1][0] == gold - 1  # 1 gold

    # A path of several hexes, like the client's clicks.
    far = next(n for n in _neighbors(target) if n in sea and n != origin)
    again = {
        **move,
        "origin": list(target),
        "steps": [{"_": "FleetStep", "to": list(far), "pickup": 0, "drop": 0}],
    }
    out = hub.handle(5, ActionMessage(again))
    assert all(isinstance(o.message, Update) for o in out), [o.message for o in out]


def load_map_cells() -> list[list[int]]:
    """The sea hexes of the 5-player map."""
    from iraklia.board import load_map_dict

    return [[t["x"], t["y"]] for t in load_map_dict(5)["tiles"] if t["kind"] == "sea"]


def _neighbors(cell: tuple[int, int]) -> list[tuple[int, int]]:
    x, y = cell
    return [(x + dx, y + dy) for dx, dy in ((1, 0), (1, 1), (0, 1), (-1, 0), (-1, -1), (0, -1))]


def test_a_player_picks_a_color_everyone_sees_it_and_it_survives_a_restore() -> None:
    from iraklia.lobby import Lobby, Room

    log: list[dict[str, Any]] = []
    hub = Hub(Lobby(recorder_for=lambda room_id: log.append))
    hub.handle(1, Join("c", "ana", 2))
    hub.handle(2, Join("c", "bob", 2))
    out = hub.handle(1, SetColor("#E0E0E0", "light"))
    for conn in (1, 2):  # the whole lobby gets the new colour
        lobby = only(out, conn)[-1]
        assert isinstance(lobby, LobbyMessage)
        assert lobby.colors == (("#e0e0e0", "light"), None)
    # too close to another player (grey chosen, seat 2's yellow): refused, nothing changes
    refused = hub.handle(2, SetColor("#e2e2de"))
    assert refused[0].message == Error(
        "couleur trop proche de celle de ana", "lobby.color_too_close", {"name": "ana"}
    )
    assert isinstance(hub.handle(1, SetColor("#EDC92A"))[0].message, Error)
    assert isinstance(hub.handle(1, SetColor("rouge"))[0].message, Error)
    assert isinstance(hub.handle(1, SetColor("#123456", "gris"))[0].message, Error)
    room = hub.lobby.room("c", 2)
    assert room.colors() == (("#e0e0e0", "light"), None)
    again = Room.restore(log, recorder=None)
    assert again is not None and again.colors() == (("#e0e0e0", "light"), None)
    hub.handle(1, SetColor(""))  # back to the seat's colour
    assert room.colors() == (None, None)


def test_a_color_too_close_to_an_empty_seat_is_refused() -> None:
    """Seat 2's yellow counts while still free: otherwise Bob would arrive with Ana's colour."""
    hub = Hub()
    hub.handle(1, Join("v", "ana", 2))
    out = hub.handle(1, SetColor("#ecc829"))
    assert out[0].message == Error(
        "couleur trop proche de celle de la place 2 (libre)",
        "lobby.color_too_close_free_seat",
        {"seat": 2},
    )
