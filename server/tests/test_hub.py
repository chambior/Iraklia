import json
from typing import Any

import msgpack

from iraklia._core import core, load_board
from iraklia.hub import Hub, Outgoing
from iraklia.protocol import (
    ActionMessage,
    Error,
    GetLegal,
    GetState,
    Join,
    Joined,
    Legal,
    LobbyMessage,
    Ping,
    Pong,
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
    state = snapshot_of(hub, 1)
    first = state["turn_order"][0]
    god = state["gods_visible"][0]
    other = first % 5 + 1
    out = hub.handle(other, ActionMessage(bid(first, god, 1)))
    assert isinstance(out[0].message, Error)  # usurpation
    out = hub.handle(first, ActionMessage(bid(first, god, 1)))
    assert sorted(int(str(o.conn)) for o in out) == [1, 2, 3, 4, 5]
    updates = [o.message for o in out]
    assert all(isinstance(u, Update) and u.events[0]["_"] == "BidPlaced" for u in updates)
    bad = hub.handle(first, ActionMessage(bid(first, "apollo")))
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
    state = snapshot_of(hub, 30)
    first = state["turn_order"][0]
    conn = 30 if first == 3 else first  # la connexion 3 a été remplacée par la 30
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
        ActionMessage({"_": "EndTurn", "player": 1, "apollo_island": None}),
        GetState(),
        Update(({"_": "TurnEnded", "player": 1},), {"cycle": 1}),
    ):
        assert decode(encode(msg)) == msg
    assert msgpack.unpackb(encode(GetState()), raw=False) == {"v": 1, "type": "get_state"}


def test_client_style_fleet_and_troop_moves_work_over_the_hub() -> None:
    """Les actions telles que le client les construit (JSON) sont acceptées et appliquées."""
    hub, _ = seated_hub()
    room = hub._sessions[5].room  # noqa: SLF001
    me = 5
    position = snapshot_of(hub, me)
    position.update(  # c'est au joueur 5 de jouer Poséidon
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
    assert after["players"][me - 1][0] == gold - 1  # 1 PO

    # Un chemin de plusieurs cases, comme les clics du client.
    far = next(n for n in _neighbors(target) if n in sea and n != origin)
    again = {
        **move,
        "origin": list(target),
        "steps": [{"_": "FleetStep", "to": list(far), "pickup": 0, "drop": 0}],
    }
    out = hub.handle(5, ActionMessage(again))
    assert all(isinstance(o.message, Update) for o in out), [o.message for o in out]


def load_map_cells() -> list[list[int]]:
    """Les cases de mer de la carte à 5 joueurs."""
    from iraklia.board import load_map_dict

    return [[t["x"], t["y"]] for t in load_map_dict(5)["tiles"] if t["kind"] == "sea"]


def _neighbors(cell: tuple[int, int]) -> list[tuple[int, int]]:
    x, y = cell
    return [(x + dx, y + dy) for dx, dy in ((1, 0), (1, 1), (0, 1), (-1, 0), (-1, -1), (0, -1))]


def test_legal_actions_are_only_given_to_the_player_who_decides() -> None:
    hub, _ = seated_hub()
    answers = {conn: only(hub.handle(conn, GetLegal()), conn)[0] for conn in range(1, 6)}
    assert all(isinstance(a, Legal) for a in answers.values())
    deciding = {a.player for a in answers.values() if isinstance(a, Legal)}
    assert len(deciding) == 1
    (current,) = deciding
    for conn, answer in answers.items():
        assert isinstance(answer, Legal)
        assert answer.truncated is False
        if conn == current:
            assert answer.actions and all(a["player"] == conn for a in answer.actions)
            assert {a["_"] for a in answer.actions} == {"PlaceBid"}
        else:
            assert answer.actions == ()


def test_every_legal_action_is_accepted_by_the_game() -> None:
    hub, _ = seated_hub()
    current = only(hub.handle(1, GetLegal()), 1)[0]
    assert isinstance(current, Legal)
    seat = current.player
    for action in current.actions:
        before = snapshot_of(hub, seat)
        room = hub._sessions[seat].room  # noqa: SLF001
        assert room.game is not None
        probe = room.game.copy()
        probe.apply(json.dumps(action))  # ne lève pas : le serveur ne propose que du légal
        assert snapshot_of(hub, seat) == before


def test_legal_actions_follow_the_game_and_need_a_started_game() -> None:
    hub = Hub()
    hub.handle(1, Join("g", "ana", players=2))
    out = hub.handle(1, GetLegal())
    assert isinstance(out[0].message, Error)  # la partie n'a pas commencé
    assert isinstance(Hub().handle("a", GetLegal())[0].message, Error)  # hors salon
    hub.handle(2, Join("g", "bob", players=2))
    first = only(hub.handle(1, GetLegal()), 1)[0]
    second = only(hub.handle(2, GetLegal()), 2)[0]
    assert isinstance(first, Legal) and isinstance(second, Legal)
    mover, before = (1, first) if first.actions else (2, second)
    chosen = before.actions[1]
    hub.handle(mover, ActionMessage(dict(chosen)))
    after = only(hub.handle(mover, GetLegal()), mover)[0]
    assert isinstance(after, Legal)
    other = only(hub.handle(3 - mover, GetLegal()), 3 - mover)[0]
    assert isinstance(other, Legal) and other.player == after.player
    assert bool(after.actions) != bool(other.actions)  # un seul des deux joueurs décide
    # la mise jouée n'est plus proposée telle quelle
    assert chosen not in (after.actions or other.actions)


def test_legal_messages_on_the_wire() -> None:
    assert msgpack.unpackb(encode(GetLegal()), raw=False) == {"v": 1, "type": "legal_actions"}
    legal = Legal(2, ({"_": "EndTurn", "player": 2},), False)
    assert decode(encode(legal)) == legal
    assert decode(encode(GetLegal())) == GetLegal()
