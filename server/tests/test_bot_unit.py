"""Robot : décisions sur des vues fabriquées, boucle réseau sur un faux serveur."""

import asyncio
import random
from typing import Any

import pytest
from websockets.asyncio.server import ServerConnection, serve

from iraklia import bot as bot_module
from iraklia.board import Board, load_map_dict
from iraklia.bot import Bot, run_bots
from iraklia.protocol import (
    ActionMessage,
    BoardMessage,
    Error,
    Joined,
    Pong,
    Update,
    decode,
    encode,
)


def view(**kw: Any) -> dict[str, Any]:
    base: dict[str, Any] = {
        "cycle": 1,
        "phase": "actions",
        "bid_cursor": 0,
        "action_cursor": 0,
        "battle": None,
        "displaced": None,
        "turn_order": [1, 2],
        "action_order": [[1, "ares"], [2, "apollo"]],
        "island_owner": [[1, 1]],
        "troops": [],
        "players": [{"id": 1, "gold": 5}, {"id": 2, "gold": None}],
        "bids": {},
        "gods_visible": ["zeus", "ares"],
        "winners": [],
    }
    return {**base, **kw}


def make_bot(seat: int = 1, **kw: Any) -> Bot:
    bot = Bot("b", random.Random(0))
    bot.seat = seat
    bot.board = Board.from_dict(load_map_dict(5))
    bot.view = view(**kw)
    return bot


def test_my_turn_depends_on_the_phase() -> None:
    bot = make_bot()
    bot.view = None
    assert not bot._my_turn()
    assert not make_bot(phase="finished")._my_turn()
    assert make_bot(phase="offerings")._my_turn()  # turn_order[0] == 1
    assert not make_bot(phase="offerings", displaced=[2])._my_turn()
    assert make_bot(phase="actions")._my_turn()
    assert not make_bot(seat=2)._my_turn()
    assert make_bot(battle={"deciding": 1})._my_turn()
    assert not make_bot(battle={"deciding": 2})._my_turn()


def test_a_bot_in_a_battle_stands() -> None:
    assert make_bot(battle={"deciding": 1}).candidates() == [{"_": "Stand", "player": 1}]


def test_a_bot_founds_its_pending_metropolis() -> None:
    kw: dict[str, Any] = {
        "pending_metropolis": 1,
        "island_owner": [[1, 1], [2, 1], [3, 2]],
        "buildings": [
            [1, ["port", "fortress"]],
            [2, ["temple", "port", "university"]],
            [3, ["university"]],
        ],
    }
    assert make_bot(**kw)._my_turn()
    assert not make_bot(seat=2, **kw)._my_turn()
    out = make_bot(**kw).candidates()
    assert sorted(m["metropolis_island"] for m in out) == [1, 2]
    assert all(m["_"] == "FoundMetropolis" and m["player"] == 1 for m in out)
    assert sorted(out[0]["remove"]) == [[1, 0], [1, 1], [2, 0], [2, 2]]
    assert make_bot(pending_metropolis=0)._my_turn()  # 0 : tour normal


def test_bids_start_with_free_gods_and_end_with_apollo() -> None:
    out = make_bot(phase="offerings", bids={"zeus": 1}).candidates()
    assert out[0]["god"] == "ares" and out[-1] == {
        "_": "PlaceBid",
        "player": 1,
        "god": "apollo",
        "amount": 0,
    }


@pytest.mark.parametrize("god", ["poseidon", "ares", "zeus", "athena", "apollo"])
def test_candidates_for_each_god_end_the_turn(god: str) -> None:
    out = make_bot(action_order=[[1, god], [2, "ares"]]).candidates()
    assert out[-1]["_"] == "EndTurn"
    if god == "apollo":
        assert "apollo_island" in out[-1]
    if god != "apollo":
        assert len(out) >= 2


def test_ares_moves_existing_troops_and_nobody_with_nothing_owned() -> None:
    out = make_bot(troops=[[1, [1, 2]]]).candidates()
    assert out[0]["_"] in ("MoveTroops", "RecruitTroops")
    assert any(m["_"] == "MoveTroops" for m in out)
    assert make_bot(island_owner=[]).candidates() == [{"_": "EndTurn", "player": 1}]


def test_a_bot_that_acted_enough_just_ends_its_turn() -> None:
    bot = make_bot()
    bot._acts = bot_module.MAX_ACTIONS_PER_TURN
    assert bot.candidates() == [{"_": "EndTurn", "player": 1}]


class FakeWs:
    def __init__(self) -> None:
        self.sent: list[bytes] = []

    async def send(self, data: bytes) -> None:
        self.sent.append(data)


async def test_handle_dispatches_every_message_kind() -> None:
    bot = Bot("b", random.Random(0), delay=0.001)
    ws = FakeWs()
    assert not await bot._handle(ws, Joined("r", 1, "t", ("b", None), False))  # type: ignore[arg-type]
    assert bot.seat == 1
    assert not await bot._handle(ws, BoardMessage(load_map_dict(5)))  # type: ignore[arg-type]
    assert bot.board is not None and not ws.sent  # pas de vue encore
    assert not await bot._handle(ws, Error("non"))  # type: ignore[arg-type]
    assert bot.errors == 1
    assert not await bot._handle(ws, Pong(1))  # type: ignore[arg-type]
    # une mise à jour où c'est mon tour : le bot joue
    assert not await bot._handle(ws, Update((), view(phase="offerings")))  # type: ignore[arg-type]
    assert isinstance(decode(ws.sent[-1]), ActionMessage)
    # la carte reçue après la vue relance les candidats
    bot.queue = []
    assert not await bot._handle(ws, BoardMessage(load_map_dict(5)))  # type: ignore[arg-type]
    assert bot.queue or len(ws.sent) > 1
    # fin de partie
    assert await bot._handle(ws, Update((), view(phase="finished")))  # type: ignore[arg-type]


async def test_run_connects_ignores_text_and_stops_when_the_game_ends() -> None:
    received: list[object] = []

    async def handler(ws: ServerConnection) -> None:
        received.append(decode(await ws.recv()))  # type: ignore[arg-type]
        await ws.send("du texte")
        await ws.send(encode(Update((), view(phase="finished"))))
        await asyncio.sleep(1)

    async with serve(handler, "127.0.0.1", 0) as srv:
        port = srv.sockets[0].getsockname()[1]
        bot = Bot("b", random.Random(0))
        await asyncio.wait_for(bot.run(f"ws://127.0.0.1:{port}", "r", 5), 5)
    assert received and bot.view is not None and bot.view["phase"] == "finished"


async def test_run_bots_starts_every_bot(monkeypatch: pytest.MonkeyPatch) -> None:
    started: list[tuple[str, str, str, int]] = []

    async def fake_run(self: Bot, url: str, room: str, players: int = 5) -> None:
        started.append((self.name, url, room, players))

    monkeypatch.setattr(Bot, "run", fake_run)
    await run_bots("ws://x", "salle", 3, players=4, seed=1)
    assert sorted(started) == [
        ("robot1", "ws://x", "salle", 4),
        ("robot2", "ws://x", "salle", 4),
        ("robot3", "ws://x", "salle", 4),
    ]


def test_command_line(monkeypatch: pytest.MonkeyPatch) -> None:
    seen: list[tuple[Any, ...]] = []

    async def fake_run_bots(*args: Any) -> None:
        seen.append(args)

    monkeypatch.setattr(bot_module, "run_bots", fake_run_bots)
    monkeypatch.setattr("sys.argv", ["bot", "--room", "x", "--count", "2", "--seed", "3"])
    bot_module.main()
    assert seen == [("ws://127.0.0.1:39039", "x", 2, 5, 3, 0.6)]
