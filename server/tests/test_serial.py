import random

import msgpack
import pytest

from iraklia.board import load_map
from iraklia.cards import Creature, God
from iraklia.creatures import BuyCreature, ChimeraEffect, FatesEffect, SylphEffect
from iraklia.engine import EndTurn, PlaceBid, apply, new_game
from iraklia.hexgrid import Hex
from iraklia.movement import FleetStep, MoveFleets
from iraklia.moves import Build
from iraklia.serial import DecodeError, decode_action, state_view, to_data


def roundtrip(action: object) -> object:
    packed = msgpack.packb(to_data(action))
    return decode_action(msgpack.unpackb(packed, raw=False))


@pytest.mark.parametrize(
    "action",
    [
        PlaceBid(2, God.ZEUS, 3),
        EndTurn(1),
        EndTurn(1, apollo_island=4),
        Build(1, 3, 0, metropolis_island=2, remove=((1, 0), (2, 1))),
        MoveFleets(1, Hex(3, 4), 2, (FleetStep(Hex(3, 5), pickup=1), FleetStep(Hex(4, 6), drop=1))),
        BuyCreature(1, 0, FatesEffect()),
        BuyCreature(2, 1, SylphEffect((MoveFleets(2, Hex(0, 0), 1, (FleetStep(Hex(1, 0)),)),))),
        BuyCreature(1, 2, ChimeraEffect(Creature.HARPY, FatesEffect())),
    ],
)
def test_actions_survive_a_msgpack_roundtrip(action: object) -> None:
    assert roundtrip(action) == action


@pytest.mark.parametrize(
    "data",
    [
        {"_": "PlaceBid", "player": 1, "god": "nope", "amount": 0},  # dieu inconnu
        {"_": "PlaceBid", "player": "1", "god": "zeus"},  # mauvais type
        {"_": "PlaceBid", "player": True, "god": "zeus"},  # booléen pas entier
        {"_": "PlaceBid", "god": "zeus"},  # champ manquant
        {"_": "PlaceBid", "player": 1, "god": "zeus", "hack": 1},  # champ inconnu
        {"_": "GameState"},  # pas une action
        {"_": "FleetStep", "to": [1, 2]},  # pas une action de premier niveau
        {"_": "MoveFleets", "player": 1, "origin": [1], "count": 1, "steps": []},  # case mal formée
        {"player": 1},
        [1, 2],
        "EndTurn",
    ],
)
def test_malformed_actions_are_rejected(data: object) -> None:
    with pytest.raises(DecodeError):
        decode_action(data)


def test_wrong_nested_type_is_rejected() -> None:
    bad = {"_": "BuyCreature", "player": 1, "slot": 0, "effect": {"_": "EndTurn", "player": 1}}
    with pytest.raises(DecodeError):
        decode_action(bad)


def test_state_view_hides_private_information() -> None:
    rng = random.Random(1)
    state, _ = new_game(load_map(5), rng)
    state, _ = apply(state, PlaceBid(state.turn_order[0], state.gods_visible[0], 1), rng)
    view = state_view(state, 2)
    assert "board" not in view
    assert view["creature_draw"] == len(state.creature_draw)
    assert isinstance(view["gods_hidden"], int)
    golds = {p["id"]: p["gold"] for p in view["players"]}
    assert golds[2] == state.player(2).gold
    assert all(g is None for pid, g in golds.items() if pid != 2)
    assert view["bids"]  # les offrandes sont publiques
    pos, (owner, count) = view["fleets"][0]  # dictionnaire à clés non textuelles : paires
    assert len(pos) == 2 and 1 <= owner <= 5 and count >= 1
    assert msgpack.unpackb(msgpack.packb(view), raw=False) == view
    assert state_view(state, None)["players"][0]["gold"] is None  # spectateur


def test_client_state_fixture_is_current() -> None:
    from .state_fixture import FIXTURE, build

    assert FIXTURE.read_text(encoding="utf-8") == build(), (
        "régénérer avec : python -m tests.state_fixture (depuis server/)"
    )


def test_client_paths_fixture_is_current() -> None:
    from .state_fixture import PATHS, build_paths

    assert PATHS.read_text(encoding="utf-8") == build_paths(), (
        "régénérer avec : python -m tests.state_fixture (depuis server/)"
    )


def test_every_client_action_in_the_shared_fixture_decodes() -> None:
    import json

    from .state_fixture import FIXTURE

    entries = json.loads((FIXTURE.parent / "actions.json").read_text(encoding="utf-8"))
    assert len(entries) >= 10
    for entry in entries:
        action = decode_action(entry["action"])
        assert action.player == entry["action"]["player"], entry["name"]
