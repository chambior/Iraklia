import msgpack
import pytest

from iraklia.protocol import (
    BoardMessage,
    Error,
    GetBoard,
    Ping,
    Pong,
    ProtocolError,
    Undo,
    decode,
    encode,
)


@pytest.mark.parametrize(
    "msg", [Ping(1), Pong(2), Error("boom"), GetBoard(5), BoardMessage({"version": 1})]
)
def test_roundtrip(msg: Ping | Pong | Error | GetBoard | BoardMessage) -> None:
    assert decode(encode(msg)) == msg


def test_rejects_garbage() -> None:
    with pytest.raises(ProtocolError):
        decode(b"\xc1")


def test_rejects_wrong_version() -> None:
    with pytest.raises(ProtocolError):
        decode(msgpack.packb({"v": 99, "type": "ping", "seq": 1}))


def test_rejects_unknown_type() -> None:
    with pytest.raises(ProtocolError):
        decode(msgpack.packb({"v": 1, "type": "nope"}))


def test_rejects_bad_field() -> None:
    with pytest.raises(ProtocolError):
        decode(msgpack.packb({"v": 1, "type": "ping", "seq": "x"}))


def test_rejects_board_without_map() -> None:
    with pytest.raises(ProtocolError):
        decode(msgpack.packb({"v": 1, "type": "board", "board": 3}))


def test_undo_message_on_the_wire() -> None:
    """Annulation du tour (docs/annulation.md) : `all` vaut faux par défaut, et est booléen."""
    for msg in (Undo(), Undo(all=True)):
        assert decode(encode(msg)) == msg
    wire = msgpack.unpackb(encode(Undo(all=True)), raw=False)
    assert wire == {"v": 1, "type": "undo", "all": True}
    assert decode(msgpack.packb({"v": 1, "type": "undo"})) == Undo(all=False)  # champ facultatif
    with pytest.raises(ProtocolError):
        decode(msgpack.packb({"v": 1, "type": "undo", "all": 1}))
