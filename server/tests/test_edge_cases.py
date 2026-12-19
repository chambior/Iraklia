"""Edge cases: invalid maps, protocol errors, game log."""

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

# --- board ------------------------------------------------------------------------------------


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


# --- creature tracks and god order ------------------------------------------------------------


# --- game log ---------------------------------------------------------------------------------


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
    assert out[0].message == Error("message inattendu côté serveur", "protocol.unexpected_message")


# --- protocol ---------------------------------------------------------------------------------


def _pack(**fields: Any) -> bytes:
    return msgpack.packb({"v": 1, **fields})  # type: ignore[no-any-return]


@pytest.mark.parametrize(
    "raw",
    [
        msgpack.packb([1, 2]),  # not a map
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
        Error("x", "lobby.bad_name", {"max": 24}),
        Error("x", "engine.bid_too_small"),
        Ping(1),
    ):
        assert decode(encode(msg)) == msg
    assert decode(_pack(type="error")) == Error("")


def test_error_code_and_args_are_optional_fields() -> None:
    raw = msgpack.unpackb(
        encode(Error("pas de carte pour 9 joueurs", "board.no_map", {"players": 9}))
    )
    assert raw == {
        "v": 1,
        "type": "error",
        "reason": "pas de carte pour 9 joueurs",
        "code": "board.no_map",
        "args": {"players": 9},
    }
    # no code, no args: the message is the same as before 1.1.1
    assert msgpack.unpackb(encode(Error("x"))) == {"v": 1, "type": "error", "reason": "x"}
    assert msgpack.unpackb(encode(Error("x", "lobby.full", {}))) == {
        "v": 1,
        "type": "error",
        "reason": "x",
        "code": "lobby.full",
    }
    for bad in ({"code": 3}, {"args": [1]}, {"args": {"a": [1]}}, {"args": {"a": True}}):
        with pytest.raises(ProtocolError):
            decode(_pack(type="error", reason="x", **bad))


def test_protocol_errors_carry_a_code_and_args() -> None:
    cases: list[tuple[bytes, str, dict[str, str | int]]] = [
        (b"\xc1", "protocol.invalid_msgpack", {}),
        (msgpack.packb([1]), "protocol.not_a_map", {}),
        (msgpack.packb({"v": 7, "type": "ping"}), "protocol.unsupported_version", {"version": "7"}),
        (_pack(type="teleport"), "protocol.unknown_type", {"type": "'teleport'"}),
        (_pack(type="ping", seq="x"), "protocol.expected_int", {"field": "seq"}),
        (_pack(type="join", room=1), "protocol.expected_string", {"field": "room"}),
        (_pack(type="action", action=[1]), "protocol.expected_map", {"field": "action"}),
        (_pack(type="board", board=[1]), "protocol.expected_map", {"field": "board"}),
        (_pack(type="undo", all="x"), "protocol.expected_bool", {"field": "all"}),
        (_pack(type="update", events=3, state={}), "protocol.expected_events", {}),
    ]
    for raw, code, args in cases:
        with pytest.raises(ProtocolError) as refused:
            decode(raw)
        assert refused.value.code == code and refused.value.params == args
        message = refused.value.to_message()
        assert message == Error(str(refused.value), code, args or None)


def test_hub_errors_carry_a_code_and_args() -> None:
    hub = Hub()
    assert hub.handle(1, GetState())[0].message == Error(
        "rejoignez d'abord un salon (join)", "lobby.join_first"
    )
    no_map = hub.handle(1, Join("g", "ana", 9))[0].message
    assert no_map == Error("pas de carte pour 9 joueurs", "board.no_map", {"players": 9})
    long_name = hub.handle(1, Join("g", "x" * 30))[0].message
    assert long_name == Error("le nom doit faire 1 à 24 caractères", "lobby.bad_name", {"max": 24})
    hub.handle(1, Join("g", "ana"))
    assert hub.handle(1, Join("h", "bob"))[0].message == Error(
        "déjà dans un salon", "lobby.already_joined"
    )
    taken = hub.handle(2, Join("g", "ana"))[0].message
    assert taken == Error("ce nom est déjà pris dans le salon", "lobby.name_taken")
    started = hub.handle(1, GetState())[0].message
    assert started == Error("la partie n'a pas commencé", "lobby.not_started")


# --- error codes and the client's English catalog ----------------------------------------------

ROOT = Path(__file__).parents[2]


def _catalog() -> dict[str, str]:
    import re

    text = (ROOT / "client" / "src" / "i18n_en_server.inc").read_text(encoding="utf-8")
    return dict(re.findall(r'^\s*\{\s*"([^"]+)"\s*,\s*"((?:[^"\\]|\\.)*)"\s*\}\s*,', text, re.M))


def test_every_error_code_has_an_english_text() -> None:
    """Every code the server can send (and every core ErrorCode) is in the client's catalog."""
    import re

    catalog = _catalog()
    error_hpp = (ROOT / "core" / "include" / "iraklia" / "error.hpp").read_text(encoding="utf-8")
    names = re.findall(r'case ErrorCode::(\w+): return "\1";', error_hpp)
    assert len(names) > 80 and "ok" in names
    codes = {f"engine.{n}" for n in names if n != "ok"}
    for source in (ROOT / "server" / "src" / "iraklia").glob("*.py"):
        text = source.read_text(encoding="utf-8")
        codes |= set(re.findall(r'"((?:lobby|protocol|board)\.[a-z_]+)"', text))
    last_island = (ROOT / "core" / "src" / "last_island.cpp").read_text(encoding="utf-8")
    for assigned in re.findall(r"(?:check\.code|first_code) = ([^;]+);", last_island):
        codes |= {f"last_island.{c}" for c in re.findall(r'"(\w+)"', assigned)}
    assert "lobby.color_too_close" in codes and "last_island.too_few_metropolises" in codes
    missing = sorted(codes - catalog.keys())
    assert not missing, missing
    unknown = sorted(catalog.keys() - codes)
    assert not unknown, unknown
