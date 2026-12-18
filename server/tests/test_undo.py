"""Annulation du tour (docs/annulation.md) : pile de sauvegardes, refus, journal, reprise."""

from __future__ import annotations

import json
import random
from typing import Any

import pytest

from iraklia._core import core, load_board
from iraklia.lobby import LobbyError, Room

Log = list[dict[str, Any]]


def _room(seed: int, log: Log | None = None, players: int = 2) -> Room:
    # départs fixés par le siège : les scénarios visent les îles et flottes de chaque siège
    room = Room(
        "salle",
        players,
        seed=seed,
        rules={"shuffle_starts": False},
        recorder=log.append if log is not None else None,
    )
    for name in "abcde"[:players]:
        room.join(name)
    room.start()
    return room


def _to_actions(room: Room) -> int:
    """Le premier joueur mise 1 sur le premier dieu, les autres sur Apollon ; renvoie ce joueur."""
    assert room.game is not None
    snap = json.loads(room.game.snapshot())
    first, god = snap["turn_order"][0], snap["gods_visible"][0]
    room.act(first, {"_": "PlaceBid", "player": first, "god": god, "amount": 1})
    while room.game.phase == "offerings":
        p = room.game.current_player
        room.act(p, {"_": "PlaceBid", "player": p, "god": "apollo", "amount": 0})
    assert room.game.current_player == first
    return int(first)


def ares_room(log: Log | None = None) -> tuple[Room, int]:
    """Graine 1 : le joueur 1 joue Arès (2 joueurs)."""
    room = _room(1, log)
    player = _to_actions(room)
    assert json.loads(room.game.snapshot())["action_order"][0][1] == "ares"  # type: ignore[union-attr]
    return room, player


def zeus_room(log: Log | None = None) -> tuple[Room, int]:
    """Graine 2 : le joueur 1 joue Zeus (2 joueurs)."""
    room = _room(2, log)
    player = _to_actions(room)
    assert json.loads(room.game.snapshot())["action_order"][0][1] == "zeus"  # type: ignore[union-attr]
    return room, player


def legal(room: Room, kind: str) -> dict[str, Any]:
    assert room.game is not None
    for action in json.loads(room.game.legal_actions()):
        if action["_"] == kind:
            return dict(action)
    raise AssertionError(f"aucune action {kind} légale")


def snap(room: Room) -> str:
    assert room.game is not None
    return room.game.snapshot()


def views(room: Room) -> list[dict[str, Any]]:
    return [room.view(seat) for seat in range(room.players + 1)]


# --- annuler -------------------------------------------------------------------------------------


def test_undo_gives_back_exactly_the_state_and_every_view() -> None:
    room, me = ares_room()
    before, seen = snap(room), views(room)
    assert room.view(me)["undo"] == 0
    room.act(me, legal(room, "RecruitTroops"))
    assert room.undoable == 1 and room.view(0)["undo"] == 1  # public : tout le monde le voit
    events = room.undo(me)
    assert snap(room) == before
    assert views(room) == seen
    assert events == [
        {
            "_": "TurnRewound",
            "player": me,
            "all": False,
            "undone": 1,
            "remaining": 0,
            "actions": [{"seq": 0, "action": events[0]["actions"][0]["action"]}],
        }
    ]
    assert events[0]["actions"][0]["action"]["_"] == "RecruitTroops"


def test_several_undos_go_back_one_move_at_a_time_most_recent_first() -> None:
    room, me = ares_room()
    states = [snap(room)]
    for kind in ("RecruitTroops", "Build", "RecruitTroops"):
        room.act(me, legal(room, kind))
        states.append(snap(room))
    assert room.undoable == 3
    for expected in reversed(states[:-1]):
        room.undo(me)
        assert snap(room) == expected
    assert room.undoable == 0
    with pytest.raises(LobbyError, match="rien à annuler"):
        room.undo(me)


def test_restart_the_turn_equals_as_many_undos() -> None:
    one, me = ares_room()
    other, _ = ares_room()
    start = snap(one)
    for room in (one, other):
        for kind in ("RecruitTroops", "Build"):
            room.act(me, legal(room, kind))
    one.undo(me)
    one.undo(me)
    events = other.undo(me, all_steps=True)
    assert snap(one) == snap(other) == start
    assert events[0]["undone"] == 2 and events[0]["remaining"] == 0 and events[0]["all"] is True
    assert [a["action"]["_"] for a in events[0]["actions"]] == [
        "Build",
        "RecruitTroops",
    ]  # récent d'abord


def test_after_an_undo_the_player_can_play_on() -> None:
    room, me = ares_room()
    room.act(me, legal(room, "Build"))
    room.undo(me)
    room.act(me, legal(room, "RecruitTroops"))
    room.act(me, legal(room, "EndTurn"))
    assert room.game is not None and room.game.current_player != me


# --- refus ---------------------------------------------------------------------------------------


def test_no_undo_during_the_offerings() -> None:
    room = _room(1)
    assert room.game is not None
    first = room.game.current_player
    room.act(first, {"_": "PlaceBid", "player": first, "god": "apollo", "amount": 0})
    with pytest.raises(LobbyError, match="tour de dieu"):
        room.undo(first)
    with pytest.raises(LobbyError, match="tour de dieu"):
        room.undo(room.game.current_player)


def test_only_the_player_whose_god_it_is_may_undo() -> None:
    room, me = ares_room()
    room.act(me, legal(room, "RecruitTroops"))
    other = 3 - me
    with pytest.raises(LobbyError, match="tour de dieu"):
        room.undo(other)
    assert room.undoable == 1  # rien n'a bougé


def test_nothing_to_undo_at_the_start_of_a_god() -> None:
    room, me = ares_room()
    with pytest.raises(LobbyError, match="rien à annuler"):
        room.undo(me)


def test_nothing_left_after_moving_on_to_the_next_god() -> None:
    room, me = ares_room()
    room.act(me, legal(room, "RecruitTroops"))
    room.act(me, legal(room, "EndTurn"))
    assert room.undoable == 0
    assert room.game is not None
    with pytest.raises(LobbyError):
        room.undo(room.game.current_player)
    with pytest.raises(LobbyError):
        room.undo(me)


def test_an_irreversible_move_is_a_wall_never_crossed() -> None:
    room, me = zeus_room()
    room.act(me, legal(room, "RecruitPriests"))
    assert room.undoable == 1
    room.act(me, legal(room, "ReplaceCreature"))  # Zeus retourne une carte : irréversible
    assert room.undoable == 0
    after_card = snap(room)
    with pytest.raises(LobbyError, match="rien à annuler"):
        room.undo(me)
    room.act(me, legal(room, "Build"))
    room.undo(me)
    assert snap(room) == after_card  # on revient juste après la carte retournée, pas avant
    track = json.loads(after_card)["creature_track"]
    assert json.loads(snap(room))["creature_track"] == track  # la carte révélée ne change jamais


def test_a_refused_undo_is_logged_and_changes_nothing() -> None:
    log: Log = []
    room, me = ares_room(log)
    before = snap(room)
    with pytest.raises(LobbyError):
        room.undo(me)
    assert log[-1]["kind"] == "rejected" and log[-1]["reason"] == "rien à annuler"
    assert snap(room) == before


# --- Chimère : un remélange caché reste annulable ----------------------------------------------


def chimera_room() -> tuple[Room, int]:
    """Le joueur 1 (Arès) a la Chimère sur la piste et les Parques dans la défausse."""
    room, me = ares_room()
    assert room.game is not None
    data = json.loads(room.game.snapshot())
    track = data["creature_track"]
    draw = [c for c in data["creature_draw"] if c not in ("chimera", "fates")]
    data["creature_track"] = ["chimera", None, None]
    data["creature_draw"] = draw + [c for c in track if c and c not in ("chimera", "fates")]
    data["creature_discard"] = ["fates"]
    room.game = core.state_from_snapshot(load_board(2), json.dumps(data), 7)
    return room, me


def test_the_chimera_reshuffle_reveals_nothing_and_can_be_undone() -> None:
    room, me = chimera_room()
    before = snap(room)
    pick = {"_": "ChimeraEffect", "pick": "fates", "effect": {"_": "FatesEffect"}}
    events = room.act(me, {"_": "BuyCreature", "player": me, "slot": 0, "effect": pick})
    assert any(e["_"] == "CreatureBought" for e in events)
    assert json.loads(snap(room))["creature_discard"] == []  # défausse repartie dans la pioche
    assert room.undoable == 1
    room.undo(me)
    assert snap(room) == before  # pioche et défausse remises dans leur ordre d'avant


# --- journal et reprise --------------------------------------------------------------------------


def test_the_log_keeps_undone_moves_and_describes_each_undo() -> None:
    log: Log = []
    room, me = ares_room(log)
    room.act(me, legal(room, "RecruitTroops"))
    room.act(me, legal(room, "Build"))
    recruit_seq, build_seq = log[-2]["seq"], log[-1]["seq"]
    room.undo(me)
    room.undo(me, all_steps=True)
    first, second = [e for e in log if e["kind"] == "undo"]
    assert first["player"] == me and first["all"] is False
    assert [u["seq"] for u in first["undone"]] == [build_seq]
    assert first["undone"][0]["action"]["_"] == "Build"
    assert second["all"] is True and [u["seq"] for u in second["undone"]] == [recruit_seq]
    assert second["state"] == json.loads(snap(room))  # l'état auquel on revient, décrit
    assert second["cycle"] == 1 and "t" in second and second["events"][0]["_"] == "TurnRewound"
    kinds = [e["kind"] for e in log if e["kind"] in ("action", "undo")]
    assert kinds[-4:] == ["action", "action", "undo", "undo"]  # les coups annulés restent


def test_a_game_with_undos_resumes_identically_with_an_empty_stack() -> None:
    log: Log = []
    room, me = ares_room(log)
    room.act(me, legal(room, "RecruitTroops"))
    room.act(me, legal(room, "Build"))
    room.undo(me)
    room.act(me, legal(room, "RecruitTroops"))
    assert room.undoable == 2
    again = Room.restore(log, recorder=None)
    assert again is not None
    assert snap(again) == snap(room)
    assert again.undoable == 0  # la pile vit en mémoire seulement
    with pytest.raises(LobbyError, match="rien à annuler"):
        again.undo(me)


def test_a_log_whose_undo_no_longer_matches_is_not_resumed() -> None:
    log: Log = []
    room, me = ares_room(log)
    room.act(me, legal(room, "RecruitTroops"))
    room.undo(me)
    undo = next(e for e in log if e["kind"] == "undo")
    undo["state"] = {"faux": True}
    assert Room.restore(log, recorder=None) is None
    undo["undone"] = []
    assert Room.restore(log, recorder=None) is None


# --- parties aléatoires --------------------------------------------------------------------------

REVEALING = {"BattleStarted", "AssaultResolved", "RetreatOffered", "Retreated", "BattleEnded"}


def _reveals(events: list[dict[str, Any]]) -> bool:
    """Oracle indépendant du cœur : le coup a-t-il révélé quelque chose ?"""
    for e in events:
        if e["_"] in REVEALING:
            return True
        if e["_"] == "CreatureEffect" and e.get("creature") == "griffin":
            return True
        if e["_"] == "TrackReplaced" and e.get("drawn") is not None:
            return True
    return False


def _turn(data: dict[str, Any]) -> tuple[Any, ...]:
    return data["cycle"], data["phase"], data["action_cursor"]


@pytest.mark.parametrize("seed", range(24))
def test_random_games_with_random_undos(seed: int) -> None:
    """Des parties jouées au hasard, avec des annulations au hasard : chaque annulation redonne
    l'état attendu par un oracle écrit à part, la partie se termine, et son journal se rejoue."""
    rng = random.Random(seed)
    log: Log = []
    room = _room(seed, log, players=2 + seed % 3)
    game = room.game
    assert game is not None
    expected: list[str] = []  # oracle : états d'avant chaque coup réversible du dieu en cours
    undos = 0
    for _ in range(20000):
        if game.phase == "finished":
            break
        player = game.current_player
        if expected and rng.random() < 0.2:
            assert room.undoable == len(expected)
            all_steps = rng.random() < 0.25
            target = expected[0] if all_steps else expected[-1]
            del expected[0 if all_steps else -1 :]
            room.undo(player, all_steps)
            undos += 1
            assert snap(room) == target
            continue
        before_raw = game.snapshot()
        before = json.loads(before_raw)
        slot = (
            before["action_order"][before["action_cursor"]]
            if before["phase"] == "actions"
            else None
        )
        events = room.act(player, rng.choice(json.loads(game.legal_actions())))
        after = json.loads(game.snapshot())
        in_turn = before["phase"] == "actions" and _turn(after) == _turn(before)
        decided_by_other = slot is not None and (player != slot[0] or before["battle"])
        if in_turn and not decided_by_other and not _reveals(events):
            expected.append(before_raw)
        else:
            expected.clear()
        assert room.undoable == len(expected)
        if expected:  # l'oracle et le serveur gardent le même état d'avant
            assert expected[-1] == room._undo[-1].state.snapshot()
    assert game.phase == "finished"
    assert undos > 0
    again = Room.restore(log, recorder=None)
    assert again is not None and snap(again) == snap(room)


# --- « Revenir après … » : ce qui a fermé l'annulation -----------------------------------------


def test_undo_after_names_the_wall_and_resets_at_the_next_god() -> None:
    room, me = zeus_room()
    assert room.view(me)["undo_after"] is None  # début du dieu : « Recommencer le tour »
    room.act(me, legal(room, "ReplaceCreature"))
    assert room.view(me)["undo_after"] == "draw"  # la carte retournée par Zeus
    assert room.view(0)["undo_after"] == "draw"  # public
    room.act(me, legal(room, "EndTurn"))
    assert room.view(me)["undo_after"] is None


def test_undo_after_the_griffin() -> None:
    room, me = ares_room()
    assert room.game is not None
    data = json.loads(room.game.snapshot())
    data["creature_track"] = ["griffin", None, None]
    data["creature_draw"] = [c for c in data["creature_draw"] if c != "griffin"]
    room.game = core.state_from_snapshot(load_board(2), json.dumps(data), 7)
    room.act(
        me,
        {
            "_": "BuyCreature",
            "player": me,
            "slot": 0,
            "effect": {"_": "GriffinEffect", "target": 3 - me},
        },
    )
    assert room.view(me)["undo_after"] == "griffin"


def test_after_a_resume_in_the_middle_of_a_god_undo_stops_at_the_resume() -> None:
    log: Log = []
    room, me = ares_room(log)
    room.act(me, legal(room, "RecruitTroops"))
    again = Room.restore(log, recorder=None)
    assert again is not None
    assert again.view(me)["undo_after"] == "resume"
