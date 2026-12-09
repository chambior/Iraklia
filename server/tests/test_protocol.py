import msgpack
import pytest

from iraklia.protocol import Error, Ping, Pong, ProtocolError, decode, encode


@pytest.mark.parametrize("msg", [Ping(1), Pong(2), Error("boom")])
def test_roundtrip(msg: Ping | Pong | Error) -> None:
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
