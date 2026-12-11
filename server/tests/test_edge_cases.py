"""Cas limites : cartes invalides, erreurs de protocole, journal de partie."""

import json
from pathlib import Path
from typing import Any

import msgpack
import pytest

from iraklia.board import Board, MapError, load_map, load_map_dict
from iraklia.gamelog import file_recorders
from iraklia.hub import Hub
from iraklia.protocol import (
    ActionMessage,
    Error,
    GetState,
    Join,
    Joined,
    Ping,
    ProtocolError,
    Update,
    decode,
    encode,
)

# --- plateau ----------------------------------------------------------------------------------


def _broken(mutate: Any) -> Board:
    data = json.loads(json.dumps(load_map_dict(5)))
    mutate(data)
    return Board.from_dict(data)


def test_board_cells_are_sea_or_land() -> None:
    board = load_map(5)
    land = next(iter(board.land))
    sea = next(iter(board.sea))
    assert board.is_sea(sea) and not board.is_sea(land)
    assert board.island_at(sea) is None


def test_map_rejects_duplicate_tiles() -> None:
    with pytest.raises(MapError, match="dupliquée"):
        _broken(lambda d: d["tiles"].append(dict(d["tiles"][0])))


def test_map_rejects_unknown_tile_kind() -> None:
    with pytest.raises(MapError, match="inconnu"):
        _broken(lambda d: d["tiles"][0].update(kind="lave"))


def test_map_rejects_land_outside_its_island() -> None:
    def mutate(d: dict[str, Any]) -> None:
        tile = next(t for t in d["tiles"] if t["kind"] == "land")
        tile["island"] = 999

    with pytest.raises(MapError, match="non reliée"):
        _broken(mutate)


def test_map_rejects_an_army_on_an_unknown_island() -> None:
    with pytest.raises(MapError, match="armée"):
        _broken(lambda d: d["armies"][0].update(island=999))


# --- pistes de créatures et ordre des dieux ---------------------------------------------------


# --- journal de partie ------------------------------------------------------------------------


def test_game_log_appends_json_lines(tmp_path: Path) -> None:
    factory = file_recorders(tmp_path / "logs")
    record = factory("salle/étrange")
    record({"a": 1})
    record({"b": "é"})
    (path,) = list((tmp_path / "logs").iterdir())
    assert path.name.endswith("-salle__trange.jsonl")
    lines = path.read_text(encoding="utf-8").splitlines()
    assert [json.loads(line) for line in lines] == [{"a": 1}, {"b": "é"}]


# --- hub --------------------------------------------------------------------------------------


def test_get_state_before_the_game_starts_is_refused() -> None:
    hub = Hub()
    hub.handle(1, Join("g", "ana"))
    out = hub.handle(1, GetState())
    assert isinstance(out[0].message, Error)


def test_server_only_messages_are_refused_from_a_client() -> None:
    hub = Hub()
    out = hub.handle(1, Update((), {}))
    assert out[0].message == Error("message inattendu côté serveur")


# --- protocole --------------------------------------------------------------------------------


def _pack(**fields: Any) -> bytes:
    return msgpack.packb({"v": 1, **fields})  # type: ignore[no-any-return]


@pytest.mark.parametrize(
    "raw",
    [
        msgpack.packb([1, 2]),  # pas une map
        _pack(type="join", room="r", name="n", token=3),
        _pack(type="join", room=3, name="n"),
        _pack(type="joined", room="r", seat=1, token="t", seats=[1], started=True),
        _pack(type="joined", room="r", seat=1, token="t", seats="x", started=True),
        _pack(type="joined", room="r", seat=1, token="t", seats=["a"], started="oui"),
        _pack(type="action", action=[1]),
        _pack(type="action", action={1: 2}),
        _pack(type="update", events=3, state={}),
        _pack(type="update", events=[1], state={}),
    ],
)
def test_malformed_messages_are_rejected(raw: bytes) -> None:
    with pytest.raises(ProtocolError):
        decode(raw)


def test_all_message_kinds_roundtrip() -> None:
    for msg in (
        Join("r", "n", 4, "tok"),
        Join("r", "n"),
        Joined("r", 2, "tok", ("a", None), False),
        GetState(),
        ActionMessage({"_": "EndTurn", "player": 1}),
        Update(({"_": "X"},), {"cycle": 1}),
        Error("x"),
        Ping(1),
    ):
        assert decode(encode(msg)) == msg
    assert decode(_pack(type="error")) == Error("")
