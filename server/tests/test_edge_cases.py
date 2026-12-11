"""Cas limites : cartes invalides, réserves vides, erreurs de protocole, journal de partie."""

import json
import random
from dataclasses import replace
from pathlib import Path
from typing import Any

import msgpack
import pytest

from iraklia import serial
from iraklia.board import Board, MapError, load_map, load_map_dict
from iraklia.cards import Creature, God
from iraklia.combat import _remove_figurine, run_assaults
from iraklia.creatures import (
    BuyCreature,
    ReplaceCreature,
    SirenEffect,
    SphinxEffect,
)
from iraklia.cycle import arrange_gods, refresh_creatures
from iraklia.engine import EndTurn, IllegalAction, PlaceBid, apply
from iraklia.figurines import PolyphemusEffect
from iraklia.gamelog import file_recorders
from iraklia.hexgrid import Hex
from iraklia.hub import Hub
from iraklia.pathfinding import reachable_in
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
from iraklia.queries import polyphemus_shore
from iraklia.state import Battle, Figurine

from .boards import make_board
from .dice import Dice
from .test_creatures import RNG, buy, set_player, stage
from .test_cycle import bare_state
from .test_figurines import play, with_fig
from .test_movement import FOE, ME, h, setup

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


def test_refresh_with_nothing_left_to_draw_leaves_the_slot_empty() -> None:
    state = replace(bare_state(cycle=1), creature_draw=(), creature_discard=())
    state = refresh_creatures(state, random.Random(0))
    assert state.creature_track == (None, None, None)


def test_gods_arrangement_needs_two_to_five_players() -> None:
    with pytest.raises(NotImplementedError):
        arrange_gods(1, 1, (), (), random.Random(0))


def test_zeus_replacing_with_empty_piles_reshuffles_the_card_itself() -> None:
    state = stage(Creature.FATES, god=God.ZEUS, gold=5)
    state = replace(state, creature_draw=(), creature_discard=())
    out, _ = apply(state, ReplaceCreature(ME, 0), RNG)
    assert out.creature_track[0] is Creature.FATES and out.creature_discard == ()


def test_zeus_replacing_with_an_empty_slot_is_refused() -> None:
    state = replace(stage(Creature.FATES, god=God.ZEUS, gold=5), creature_track=(None,) * 3)
    with pytest.raises(IllegalAction):
        apply(state, ReplaceCreature(ME, 0), RNG)
    with pytest.raises(IllegalAction):
        apply(stage(Creature.FATES, god=God.ZEUS), ReplaceCreature(ME, 7), RNG)


# --- créatures --------------------------------------------------------------------------------


def test_siren_with_empty_reserve_can_take_from_a_stack() -> None:
    mine = {h(1): (ME, 1), h(2): (ME, 1), h(4): (ME, 6)}  # 8 flottes en jeu
    state = stage(Creature.SIREN, fleets={**mine, h(3): (FOE, 1)}, gold=10)
    out, _ = buy(state, SirenEffect(h(3), take_from=h(4)))
    assert out.fleets[h(4)] == (ME, 5) and out.fleets[h(3)] == (ME, 1)


def test_sphinx_sells_a_lone_fleet_and_one_troop_of_a_stack() -> None:
    state = stage(Creature.SPHINX, fleets={h(1): (ME, 1)}, troops={1: (ME, 2)}, gold=10)
    out, _ = buy(state, SphinxEffect(fleets=(h(1),), troops=(1,)))
    assert out.fleets == {} and out.troops == {1: (ME, 1)}
    with pytest.raises(IllegalAction):
        buy(state, SphinxEffect())  # rien à revendre
    with pytest.raises(IllegalAction):
        buy(state, SphinxEffect(fleets=(h(5),)))  # pas de flotte là
    with pytest.raises(IllegalAction):
        buy(state, SphinxEffect(troops=(2,)))  # pas de troupe là
    with pytest.raises(IllegalAction):
        buy(set_player(state, ME, philosophers=0), SphinxEffect(philosophers=1))


def test_buying_the_same_effect_type_for_another_creature_is_refused() -> None:
    state = stage(Creature.SPHINX, gold=10)
    with pytest.raises(IllegalAction):
        apply(state, BuyCreature(ME, 0, SirenEffect(h(3))), RNG)


# --- figurines et combats ---------------------------------------------------------------------


def test_two_polyphemus_on_one_island_cancel_out() -> None:
    state = with_fig(stage(Creature.POLYPHEMUS, gold=10), Creature.POLYPHEMUS, FOE, 3)
    out, events = play(state, PolyphemusEffect(3))
    assert out.figurines == ()
    assert "annulé" in str(events[-1])
    with pytest.raises(IllegalAction):
        play(state, PolyphemusEffect(3, pushes=((h(3), h(4)),)))


def test_shore_of_polyphemus_ignores_other_figurines() -> None:
    state = stage(Creature.FATES)
    assert polyphemus_shore(state) == set()
    chiron = replace(state, figurines=(Figurine(Creature.CHIRON, FOE, 3),))
    assert polyphemus_shore(chiron) == set()
    poly = replace(state, figurines=(Figurine(Creature.POLYPHEMUS, FOE, 3),))
    assert polyphemus_shore(poly)


def test_removing_a_figurine_that_is_not_there_changes_nothing() -> None:
    state = stage(Creature.FATES)
    assert _remove_figurine(state, Creature.MINOTAUR, 2) is state


def test_a_battle_without_retreat_goes_on_until_one_side_falls() -> None:
    state = setup(
        God.ARES, troops={2: (FOE, 3)}, owners={1: ME, 2: FOE, 3: 0}
    )  # aucune flotte : personne ne peut battre en retraite
    state = replace(state, battle=Battle("land", 2, ME, 3, FOE))
    state, events = run_assaults(state, Dice())  # égalités à répétition
    assert state.battle is None
    assert sum(type(e).__name__ == "AssaultResolved" for e in events) == 3


# --- pathfinding ------------------------------------------------------------------------------


def test_reachable_from_land_is_empty() -> None:
    board = make_board([(1, 0)], {1: [(0, 0)]})
    assert reachable_in(board, Hex(0, 0), 3) == {}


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


# --- sérialisation ----------------------------------------------------------------------------


def test_decoder_reports_malformed_values() -> None:
    build = serial._build
    assert build(int | None, None) is None
    with pytest.raises(serial.DecodeError, match="absente"):
        build(int | str, None)
    assert build(int | str, "x") == "x"
    with pytest.raises(serial.DecodeError):
        build(int | str, 1.5)
    with pytest.raises(serial.DecodeError, match="liste"):
        build(tuple[int, ...], 3)
    with pytest.raises(serial.DecodeError, match="2 éléments"):
        build(tuple[int, int], [1])
    assert build(tuple[int, str], [1, "a"]) == (1, "a")
    assert build(bool, True) is True
    with pytest.raises(serial.DecodeError, match="booléen"):
        build(bool, 1)
    assert build(str, "a") == "a"
    with pytest.raises(serial.DecodeError, match="chaîne"):
        build(str, 1)
    assert build(EndTurn, {"_": "EndTurn", "player": 1}) == EndTurn(1)
    with pytest.raises(serial.DecodeError, match="non géré"):
        build(float, 1.0)


def test_actions_decoded_from_unknown_classes_are_refused() -> None:
    with pytest.raises(serial.DecodeError):
        serial.decode_action({"_": "Nope"})
    with pytest.raises(serial.DecodeError):
        serial.decode_action({"_": "PlaceBid", "player": 1, "god": "zeus", "amount": "x"})
    assert serial.decode_action({"_": "PlaceBid", "player": 1, "god": "zeus", "amount": 1}) == (
        PlaceBid(1, God.ZEUS, 1)
    )
