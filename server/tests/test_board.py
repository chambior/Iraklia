import json

import pytest

from iraklia.board import Board, MapError, available_maps, load_map, load_map_dict
from iraklia.hexgrid import Hex

PLAYER_COUNTS = available_maps()


def test_a_map_exists_for_every_player_count() -> None:
    assert PLAYER_COUNTS == [2, 3, 4, 5]


@pytest.mark.parametrize("players", PLAYER_COUNTS)
def test_shipped_maps_are_consistent(players: int) -> None:
    board = load_map(players)
    assert board.players == players
    # each player has at least one starting fleet and army
    assert {p for p, _ in board.fleets} == set(range(1, players + 1))
    assert {p for p, _ in board.armies} == set(range(1, players + 1))
    # islands are made of neighbouring land hexes
    for island in board.islands.values():
        seen = {island.tiles[0]}
        todo = [island.tiles[0]]
        while todo:
            for n in todo.pop().neighbors():
                if n in island.tiles and n not in seen:
                    seen.add(n)
                    todo.append(n)
        assert seen == set(island.tiles), f"île {island.id} non connexe"
    # the sea is all one piece: a fleet can go anywhere
    start = next(iter(board.sea))
    seen_sea = {start}
    todo = [start]
    while todo:
        for n in todo.pop().neighbors():
            if n in board.sea and n not in seen_sea:
                seen_sea.add(n)
                todo.append(n)
    assert seen_sea == set(board.sea)


def test_five_player_map_facts() -> None:
    board = load_map(5)
    assert len(board.sea) + len(board.land) == 91  # hexagon of radius 5
    assert len(board.islands) == 13
    assert len(board.fleets) == 10
    assert board.island_at(Hex(0, 1)) is not None


def test_missing_map() -> None:
    with pytest.raises(MapError):
        load_map(6)


def test_rejects_bad_maps() -> None:
    data = load_map_dict(5)
    with pytest.raises(MapError):
        Board.from_dict({**data, "version": 2})
    with pytest.raises(MapError):
        Board.from_dict({"version": 1})
    broken = json.loads(json.dumps(data))
    broken["fleets"][0]["x"], broken["fleets"][0]["y"] = 0, 1  # on an island
    with pytest.raises(MapError):
        Board.from_dict(broken)


@pytest.mark.parametrize("players", [2, 3, 4])
def test_generated_maps_are_fair_at_the_start(players: int) -> None:
    """Each player: 2 islands, 2 fleets, 2 armies, and 2 gold income (rulebook p. 7-8)."""
    board = load_map(players)
    for player in range(1, players + 1):
        mine = [i for i in board.islands.values() if i.owner == player]
        assert len(mine) == 2
        mine_fleets = [h for p, h in board.fleets if p == player]
        assert len(mine_fleets) == 2
        # income: island cornucopias + sea cornucopia under a fleet (sea trade)
        assert sum(i.horns for i in mine) + sum(h in board.horns_at_sea for h in mine_fleets) == 2
        assert sum(1 for p, _ in board.armies if p == player) == 2
