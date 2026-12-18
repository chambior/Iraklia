import json
from pathlib import Path
from typing import Any

import pytest

from iraklia._core import core, load_board
from iraklia.gamelog import file_recorders, load_resumable
from iraklia.lobby import Lobby, LobbyError, Room, with_kraken_path


def bid(player: int, god: str, amount: int = 0) -> dict[str, Any]:
    return {"_": "PlaceBid", "player": player, "god": god, "amount": amount}


def full_room() -> Room:
    room = Room("salle", 5, seed=1)
    for name in "abcde":
        room.join(name)
    return room


def test_players_take_seats_in_order_and_get_a_token() -> None:
    room = Room("salle", 5)
    assert room.join("ana")[0] == 1 and room.join("bob")[0] == 2
    seat, token = room.join("cyd")
    assert seat == 3 and len(token) == 32
    assert room.names() == ["ana", "bob", "cyd", None, None]


def test_join_rules() -> None:
    room = Room("salle", 5)
    _, token = room.join("ana")
    with pytest.raises(LobbyError):
        room.join("ana")  # nom pris
    with pytest.raises(LobbyError):
        room.join("   ")
    with pytest.raises(LobbyError):
        room.join("x" * 25)
    assert room.join("", token) == (1, token)  # reconnexion avec le jeton
    with pytest.raises(LobbyError):
        room.join("", "mauvais")


def test_room_validation() -> None:
    for bad_id in ("", "a b", "x" * 33, "é"):
        with pytest.raises(LobbyError):
            Room(bad_id, 5)
    with pytest.raises(LobbyError):
        Room("ok", 1)  # pas de carte à 1 joueur
    with pytest.raises(LobbyError):
        Room("ok", 9)


def test_game_starts_when_full_and_not_before() -> None:
    room = Room("salle", 5, seed=1)
    room.join("a")
    with pytest.raises(LobbyError):
        room.start()
    for name in "bcde":
        room.join(name)
    events = room.start()
    assert room.started and events
    with pytest.raises(LobbyError):
        room.join("f")  # complet, et en cours
    with pytest.raises(LobbyError):
        room.start()


def test_a_started_game_still_accepts_reconnection() -> None:
    room = full_room()
    _, token = room.seats[2].name, room.seats[2].token  # type: ignore[union-attr]
    room.start()
    assert room.join("", token)[0] == 3


def test_actions_are_applied_for_the_right_player_only() -> None:
    room = full_room()
    with pytest.raises(LobbyError):
        room.act(1, {"_": "EndTurn", "player": 1})  # avant le début
    room.start()
    assert room.game is not None
    state = json.loads(room.game.snapshot())
    first, god = state["turn_order"][0], state["gods_visible"][0]
    other = first % 5 + 1
    with pytest.raises(LobbyError):
        room.act(other, bid(first, god, 1))  # usurpation
    events = room.act(first, bid(first, god, 1))
    assert events and events[0]["_"] == "BidPlaced"
    with pytest.raises(LobbyError):
        room.act(first, bid(first, "apollo"))  # ce n'est plus son tour (action illégale)


def test_malformed_actions_are_refused_without_a_crash() -> None:
    room = full_room()
    room.start()
    assert room.game is not None
    first = json.loads(room.game.snapshot())["turn_order"][0]
    for action in (
        {"_": "Teleport", "player": first},  # action inconnue
        {"_": "PlaceBid", "player": first, "god": "zeus", "amount": "beaucoup"},
        {"_": "PlaceBid", "player": first, "god": "zeus", "amount": 1, "extra": object()},
    ):
        with pytest.raises(LobbyError):
            room.act(first, action)


def test_lobby_reuses_rooms_and_limits_their_number() -> None:
    lobby = Lobby()
    assert lobby.room("x", 5) is lobby.room("x", 5)
    lobby.MAX_ROOMS = 2
    lobby.room("y", 5)
    with pytest.raises(LobbyError):
        lobby.room("z", 5)


def test_recorded_game_can_be_replayed_exactly() -> None:
    """Le journal (graine + actions acceptées) suffit à reconstruire la partie, dés compris."""
    log: list[dict[str, object]] = []
    room = Room("salle", 5, recorder=log.append)
    for name in ("a", "robot2", "c", "d", "e"):
        room.join(name)
    room.start()
    assert room.game is not None
    first = json.loads(room.game.snapshot())["turn_order"][0]
    with pytest.raises(LobbyError):
        room.act(first, {"_": "EndTurn", "player": first})  # refusé : hors phase d'actions
    room.act(first, bid(first, "zeus", 1))

    assert [e["kind"] for e in log] == ["join"] * 5 + ["start", "rejected", "action"]
    assert [e["seq"] for e in log] == list(range(1, 9))
    log = [e for e in log if e["kind"] != "join"]
    assert log[0]["bots"] == [False, True, False, False, False]
    assert log[0]["rng"] == "pcg32"

    replay = core.new_game(load_board(5), int(str(log[0]["seed"])))
    for entry in log:
        if entry["kind"] == "action":
            replay.apply(json.dumps(entry["action"]))
    assert replay.snapshot() == room.game.snapshot()


def _play_a_bit(room: Room) -> None:
    assert room.game is not None
    snapshot = json.loads(room.game.snapshot())
    first = snapshot["turn_order"][0]
    room.act(first, bid(first, snapshot["gods_visible"][0], 1))


def test_a_room_is_restored_from_its_log_with_seats_tokens_and_game() -> None:
    log: list[dict[str, object]] = []
    room = Room("salle", 2, recorder=log.append)
    token_a = room.join("a")[1]
    token_b = room.join("b")[1]
    room.start()
    _play_a_bit(room)
    room.note("connect", seat=1, reconnect=False)  # les notes ne changent pas la reprise
    assert room.game is not None

    again = Room.restore(log, recorder=None)
    assert again is not None and again.game is not None
    assert again.game.snapshot() == room.game.snapshot()
    assert again.join("ignoré", token_a)[0] == 1 and again.join("ignoré", token_b)[0] == 2
    assert again.names() == ["a", "b"]
    # la reprise continue la numérotation et le même journal
    more: list[dict[str, object]] = []
    again._recorder = more.append
    _play_a_bit_second = json.loads(again.game.snapshot())["turn_order"]
    assert _play_a_bit_second and more == []
    again.note("connect", seat=2, reconnect=True)
    assert more[0]["seq"] == len(log) + 1


def test_a_log_whose_events_no_longer_match_is_not_resumed(
    caplog: pytest.LogCaptureFixture,
) -> None:
    """Règles changées entre l'écriture du journal et la reprise : on ne reprend pas en silence."""
    log: list[dict[str, object]] = []
    room = Room("salle", 2, recorder=log.append)
    room.join("a")
    room.join("b")
    room.start()
    _play_a_bit(room)
    assert Room.restore(log, recorder=None) is not None  # même moteur : reprise à l'identique
    action = next(e for e in log if e["kind"] == "action")
    action["events"] = [{"_": "BidPlaced", "player": 9, "god": "zeus", "amount": 99}]
    with caplog.at_level("WARNING", logger="iraklia.lobby"):
        assert Room.restore(log, recorder=None) is None
    assert "ne redonne pas les mêmes événements" in caplog.text


def test_logs_on_disk_resume_after_a_restart(tmp_path: Path) -> None:
    lobby = Lobby(file_recorders(tmp_path))
    room = lobby.room("partie", 2)
    room.join("a")
    room.join("b")
    room.start()
    _play_a_bit(room)
    waiting = lobby.room("attente", 2)
    waiting.join("seul")
    path = next(tmp_path.glob("*-partie.jsonl"))
    with path.open("a", encoding="utf-8") as f:
        f.write('{"seq":99,"t":1,"room":"partie","kind":"act')  # dernière ligne coupée

    fresh = Lobby(file_recorders(tmp_path))
    assert fresh.restore(load_resumable(tmp_path)) == 2
    assert room.game is not None and fresh.rooms["partie"].game is not None
    assert fresh.rooms["partie"].game.snapshot() == room.game.snapshot()
    assert fresh.rooms["attente"].names() == ["seul", None]
    # la partie reprise écrit à la suite du même fichier
    fresh.rooms["partie"].note("connect", seat=1, reconnect=True)
    assert path.read_text(encoding="utf-8").splitlines()[-1].count('"kind":"connect"') == 1
    assert len(list(tmp_path.glob("*-partie.jsonl"))) == 1


def test_a_log_that_cannot_be_replayed_does_not_stop_the_server(tmp_path: Path) -> None:
    (tmp_path / "20260101-000000-vieux.jsonl").write_text(
        '{"seq":1,"t":1,"room":"vieux","kind":"start","players":2,"names":["a","b"],'
        '"bots":[false,false],"seed":1,"events":[]}\n',
        encoding="utf-8",
    )
    assert Lobby().restore(load_resumable(tmp_path)) == 0  # ancien moteur : pas de champ rng


# --- reprise : revue de la 1.0.2 ------------------------------------------------------------


def _started_log(tmp_path: Path, room_id: str) -> tuple[Lobby, Path]:
    lobby = Lobby(file_recorders(tmp_path))
    room = lobby.room(room_id, 2)
    room.join("a")
    room.join("b")
    room.start()
    _play_a_bit(room)
    return lobby, next(tmp_path.glob(f"*-{room_id}.jsonl"))


def _age(path: Path, hours: float) -> None:
    """Vieillit toutes les lignes d'un journal de `hours` heures."""
    lines = [json.loads(line) for line in path.read_text(encoding="utf-8").splitlines()]
    for e in lines:
        e["t"] = float(e["t"]) - hours * 3600
    path.write_text("".join(json.dumps(e) + "\n" for e in lines), encoding="utf-8")


def test_an_abandoned_game_is_no_longer_resumed_after_its_idle_limit(tmp_path: Path) -> None:
    _, path = _started_log(tmp_path, "abandon")
    assert len(load_resumable(tmp_path)) == 1  # récente : reprise
    _age(path, 73)
    assert load_resumable(tmp_path) == []  # plus de 72 h sans activité : oubliée


def test_at_most_max_rooms_are_restored_the_most_recent_first(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    monkeypatch.setattr(Lobby, "MAX_ROOMS", 2)
    for i, hours in enumerate((3, 1, 2)):
        _, path = _started_log(tmp_path, f"s{i}")
        _age(path, hours)
    fresh = Lobby()
    assert fresh.restore(load_resumable(tmp_path)) == 2
    assert set(fresh.rooms) == {"s1", "s2"}  # la plus ancienne (s0) est laissée


def test_a_full_lobby_forgets_idle_or_finished_rooms_to_open_new_ones(
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    monkeypatch.setattr(Lobby, "MAX_ROOMS", 2)
    lobby = Lobby()
    old = lobby.room("vieux", 2)
    lobby.room("actif", 2)
    with pytest.raises(LobbyError, match="trop de salons"):
        lobby.room("nouveau", 2)
    old.last_active -= 25 * 3600  # jamais démarré, plus de 24 h
    assert lobby.room("nouveau", 2).id == "nouveau"
    assert set(lobby.rooms) == {"actif", "nouveau"}


def test_a_damaged_log_never_stops_the_others_nor_the_server(tmp_path: Path) -> None:
    _started_log(tmp_path, "bon")
    # accent coupé au milieu (octet UTF-8 incomplet), ligne qui n'est pas un objet, salon sans nom,
    # heure illisible
    (tmp_path / "20260101-000001-abime.jsonl").write_bytes(
        b'{"seq":1,"t":1,"room":"abime","kind":"join","name":"Ren\xc3'
    )
    (tmp_path / "20260101-000002-liste.jsonl").write_text("[1, 2]\n42\n", encoding="utf-8")
    (tmp_path / "20260101-000003-sans.jsonl").write_text(
        '{"seq":1,"kind":"join"}\n', encoding="utf-8"
    )
    (tmp_path / "20260101-000004-heure.jsonl").write_text(
        '{"seq":1,"t":"hier","room":"heure","kind":"join","seat":1,"name":"a","token":"x","players":2}\n',
        encoding="utf-8",
    )
    resumable = load_resumable(tmp_path)
    fresh = Lobby()
    fresh.restore(resumable)
    assert "bon" in fresh.rooms


def test_a_different_setup_is_not_resumed(tmp_path: Path, caplog: pytest.LogCaptureFixture) -> None:
    log: list[dict[str, object]] = []
    room = Room("salle", 2, recorder=log.append)
    room.join("a")
    room.join("b")
    room.start()
    start = next(e for e in log if e["kind"] == "start")
    start["events"] = [{"_": "CycleStarted", "cycle": 99}]  # le moteur ne tire plus la même chose
    with caplog.at_level("WARNING", logger="iraklia.lobby"):
        assert Room.restore(log, recorder=None) is None
    assert "mise en place" in caplog.text


@pytest.mark.skipif(__import__("os").name == "nt", reason="droits Unix")
def test_logs_are_private_to_the_server_account(tmp_path: Path) -> None:
    import stat

    logs = tmp_path / "journaux"
    _started_log(logs, "prive")
    assert stat.S_IMODE(logs.stat().st_mode) == 0o700
    for f in logs.glob("*.jsonl"):
        assert stat.S_IMODE(f.stat().st_mode) == 0o600  # il contient des jetons de siège


def test_an_action_with_raw_bytes_is_refused_not_fatal(tmp_path: Path) -> None:
    lobby, path = _started_log(tmp_path, "octets")
    room = lobby.rooms["octets"]
    with pytest.raises(LobbyError):
        room.act(1, {"_": "PlaceBid", "player": b"\x01", "god": "zeus", "amount": 1})
    with pytest.raises(LobbyError):
        room.act(1, {"_": "PlaceBid", "player": 1, "god": b"zeus", "amount": 1})
    assert '"kind":"rejected"' in path.read_text(encoding="utf-8")


def test_purge_keeps_rooms_with_connected_players(monkeypatch: pytest.MonkeyPatch) -> None:
    """Une partie finie dont l'écran de fin est encore affiché ne doit pas être oubliée."""
    monkeypatch.setattr(Lobby, "MAX_ROOMS", 1)
    lobby = Lobby()
    shown = lobby.room("fin", 2)
    shown.last_active -= 100 * 3600
    lobby.in_use = lambda room: room is shown
    with pytest.raises(LobbyError, match="trop de salons"):
        lobby.room("autre", 2)
    lobby.in_use = lambda room: False
    assert lobby.room("autre", 2).id == "autre"


def test_kraken_path_added_to_sent_event_only() -> None:
    effect = {"_": "KrakenEffect", "start": [1, 6], "path": [[0, 5]]}
    events: list[dict[str, Any]] = [
        {"_": "CreatureBought", "creature": "kraken", "player": 4, "slot": 1, "cost": 1},
        {
            "_": "CreatureEffect",
            "creature": "kraken",
            "detail": "Kraken en Hex(x=0, y=5)",
            "player": 4,
        },
    ]
    sent = with_kraken_path(events, {"_": "BuyCreature", "player": 4, "slot": 1, "effect": effect})
    assert sent[1]["start"] == [1, 6] and sent[1]["path"] == [[0, 5]]
    assert sent[0] == events[0] and "start" not in events[1]  # le journal garde l'événement du cœur
    chimera = {"_": "ChimeraEffect", "pick": "kraken", "effect": effect}
    assert with_kraken_path(events, {"_": "BuyCreature", "effect": chimera})[1]["path"] == [[0, 5]]
    assert with_kraken_path(events, {"_": "EndTurn", "player": 4}) is events
