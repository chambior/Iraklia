"""L'outil en ligne de commande pour un joueur LLM (tools/iraklia_llm.py) : ce qu'il lit, écrit."""

import importlib.util
import json
import random
import re
from pathlib import Path
from typing import Any

import pytest

from iraklia._core import core, load_board

ROOT = Path(__file__).resolve().parents[2]


def _load_tool() -> Any:
    spec = importlib.util.spec_from_file_location("iraklia_llm", ROOT / "tools" / "iraklia_llm.py")
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


llm = _load_tool()


def _map(players: int) -> dict[str, Any]:
    path = ROOT / "server" / "src" / "iraklia" / "maps" / f"{players}p.json"
    data: dict[str, Any] = json.loads(path.read_text(encoding="utf-8"))
    return data


def _names(players: int) -> list[str | None]:
    return [f"nom{i}" for i in range(1, players + 1)]


@pytest.mark.parametrize("players", [2, 3, 5])
def test_every_position_move_and_event_reads_as_text(players: int) -> None:
    carte = llm.Carte(_map(players))
    assert "île 1" in carte.texte()
    for seed in range(5):
        state = core.new_game(load_board(players), seed, "{}")
        rng = random.Random(seed)
        for _ in range(200):
            if state.phase == "finished":
                break
            me = state.current_player
            view = json.loads(state.view(me))
            assert llm.acteur(view) == me  # le joueur qui doit décider, lu dans la vue seule
            text = llm.decrire_etat(carte, view, me, _names(players), [5] * players)
            assert "C'EST À TOI DE JOUER" in text and "environ 5 PO" in text
            other = me % players + 1
            assert "pas à toi" in llm.decrire_etat(carte, json.loads(state.view(other)), other)

            actions = json.loads(state.legal_actions())
            reading = llm.Lecture(carte, view, me, _names(players))
            moves = llm.ranger_coups(reading, actions)
            assert len(moves) == len(actions)
            assert all("non décrit" not in text for _, text, _ in moves)
            listing = llm.lister_coups(reading, moves, categorie="")
            for k, (category, _, action) in enumerate(moves):
                if action["_"] != "PlaceBid":  # les mises d'un dieu tiennent sur une ligne
                    assert re.search(rf"^\s+{k + 1}\. ", listing, re.MULTILINE), (category, k)

            events = json.loads(state.apply(json.dumps(rng.choice(actions))))
            for event in events:
                line = llm.decrire_evenement(event, lambda p: f"J{p}")
                assert line and not line.startswith("(événement"), event


def test_bids_of_a_god_share_one_line_with_their_numbers() -> None:
    carte = llm.Carte(_map(2))
    state = core.new_game(load_board(2), 1, "{}")
    me = state.current_player
    reading = llm.Lecture(carte, json.loads(state.view(me)), me)
    moves = llm.ranger_coups(reading, json.loads(state.legal_actions()))
    listing = llm.lister_coups(reading, moves)
    ranges = re.findall(r"(\d+) à (\d+)\. Miser sur \S+ de (\d+) à (\d+) PO", listing)
    assert len(ranges) == 3  # trois dieux visibles à 2 joueurs
    for first, last, low, high in ranges:
        assert moves[int(first) - 1][2]["amount"] == int(low)
        assert moves[int(last) - 1][2]["amount"] == int(high)
    assert moves[-1][2] == {"_": "PlaceBid", "amount": 0, "god": "apollo", "player": me}


def test_long_categories_are_summarised() -> None:
    carte = llm.Carte(_map(2))
    state = core.new_game(load_board(2), 1, "{}")
    reading = llm.Lecture(carte, json.loads(state.view(1)), 1)
    end = {"_": "EndTurn", "apollo_island": None, "player": 1}
    troops = [{"_": "RecruitTroops", "islands": [1 + k % 2], "player": 1} for k in range(70)]
    moves = llm.ranger_coups(reading, [end, *troops])
    short = llm.lister_coups(reading, moves)
    assert "70 coups" in short and "coups --categorie" in short
    assert len(llm.lister_coups(reading, moves, categorie="recruter").splitlines()) == 71
    assert llm.lister_coups(reading, moves, filtre="passer la main").count("\n") == 1


def test_brain_lists_the_legal_moves_without_choosing() -> None:
    exe = llm.cerveau_exe()
    if exe is None:
        pytest.skip("iraklia-netbot n'est pas compilé")
    brain = llm.Cerveau(exe)
    try:
        start = {"board": _map(2), "seat": 1, "bot": "look", "rules": None}
        assert brain.ask(start) == {"ready": True}
        state = core.new_game(load_board(2), 3, "{}")
        rng = random.Random(3)
        for _ in range(40):
            view = json.loads(state.view(1))
            assert brain.ask({"events": [], "state": view, "observe": True}) == {"action": None}
            answer = brain.ask({"legal": True})
            if "actions" not in answer:
                pytest.skip("iraklia-netbot d'avant le message `legal` : à recompiler")
            assert answer["player"] == state.current_player
            legal = json.loads(state.legal_actions())
            if state.current_player == 1:  # nos coups : ceux du cœur (l'or des autres est caché)
                assert all(action in answer["actions"] for action in legal)
            assert answer["gold"][0] == state.gold(1)
            state.apply(json.dumps(rng.choice(legal)))
    finally:
        brain.close()
