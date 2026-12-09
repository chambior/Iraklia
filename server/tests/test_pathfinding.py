from collections.abc import Collection

from iraklia.board import Board
from iraklia.hexgrid import Hex
from iraklia.pathfinding import army_destinations, reachable_in

from .boards import make_board


def path_between(
    board: Board, start: Hex, goal: Hex, enemies: Collection[Hex] | None = None
) -> list[Hex] | None:
    """Plus court chemin start -> goal (extrémités incluses) d'après `reachable_in`, ou None."""
    if start not in board.sea:
        return None
    if goal == start:
        return [start]
    path = reachable_in(board, start, 10_000, enemies or ()).get(goal)
    return None if path is None else [start, *path]


# Une rangée de mer (0..6, 0) et (0..6, 1) ; une île au milieu de la rangée y=0.
SEA_ROW = [(x, y) for y in range(3) for x in range(7) if (x, y) != (3, 0)]
BOARD = make_board(SEA_ROW, {1: [(3, 0)]})


def test_straight_path() -> None:
    path = path_between(BOARD, Hex(0, 1), Hex(6, 1))
    assert path is not None
    assert path[0] == Hex(0, 1) and path[-1] == Hex(6, 1)
    assert len(path) == 7


def test_path_is_contiguous_and_shortest() -> None:
    path = path_between(BOARD, Hex(0, 0), Hex(6, 0))
    assert path is not None
    assert all(a in b.neighbors() for a, b in zip(path, path[1:], strict=False))
    assert Hex(3, 0) not in path  # contourne l'île
    assert len(path) - 1 == 7  # la ligne droite (6 pas) est coupée par l'île : +1


def test_same_start_and_goal() -> None:
    assert path_between(BOARD, Hex(1, 1), Hex(1, 1)) == [Hex(1, 1)]


def test_land_or_off_map_is_unreachable() -> None:
    assert path_between(BOARD, Hex(0, 1), Hex(3, 0)) is None
    assert path_between(BOARD, Hex(0, 1), Hex(99, 99)) is None


def test_enemy_fleet_is_a_wall_but_can_be_the_destination() -> None:
    corridor = make_board([(x, 0) for x in range(5)], {})
    enemy = [Hex(2, 0)]
    assert path_between(corridor, Hex(0, 0), Hex(4, 0), enemy) is None
    assert path_between(corridor, Hex(0, 0), Hex(2, 0), enemy) == [Hex(0, 0), Hex(1, 0), Hex(2, 0)]


def test_enemy_wall_forces_detour_or_blocks() -> None:
    assert path_between(BOARD, Hex(0, 1), Hex(6, 1), [Hex(3, 1)]) is not None  # passe par y=2
    wall = [Hex(3, 1), Hex(3, 2)]  # avec l'île en (3,0), toute la colonne x=3 est fermée
    assert path_between(BOARD, Hex(0, 1), Hex(6, 1), wall) is None


# --- armées -------------------------------------------------------------------------------
ARCHI = make_board(
    [(x, 0) for x in range(1, 6)],
    {1: [(0, 0)], 2: [(6, 0)], 3: [(3, 1)]},
)


def test_army_needs_a_chain_of_own_fleets() -> None:
    assert army_destinations(ARCHI, [], 1) == set()
    assert army_destinations(ARCHI, [Hex(1, 0)], 1) == set()  # île 3 et 2 trop loin
    chain = [Hex(x, 0) for x in range(1, 6)]
    assert army_destinations(ARCHI, chain, 1) == {2, 3}


def test_chain_must_touch_the_starting_island() -> None:
    assert army_destinations(ARCHI, [Hex(x, 0) for x in range(2, 6)], 1) == set()


def test_broken_chain() -> None:
    assert army_destinations(ARCHI, [Hex(1, 0), Hex(2, 0), Hex(4, 0), Hex(5, 0)], 1) == {3}


def test_reachable_in_matches_find_path_lengths() -> None:
    board = make_board([(x, 0) for x in range(0, 8)], {1: [(0, 1)]})
    reach = reachable_in(board, Hex(0, 0), 3)
    assert set(reach) == {Hex(x, 0) for x in (1, 2, 3)}
    assert all(len(path) == Hex(0, 0).distance(cell) for cell, path in reach.items())
    for cell, path in reach.items():
        found = path_between(board, Hex(0, 0), cell)
        assert found is not None and len(found) - 1 == len(path)


def test_reachable_in_stops_at_enemies_and_obeys_walls() -> None:
    board = make_board([(x, 0) for x in range(0, 8)], {1: [(0, 1)]})
    reach = reachable_in(board, Hex(0, 0), 5, enemy_fleets=[Hex(2, 0)])
    assert (
        Hex(2, 0) in reach and Hex(3, 0) not in reach
    )  # on entre chez l'ennemi, sans le traverser
    reach = reachable_in(board, Hex(0, 0), 5, blocked=[Hex(2, 0)])
    assert set(reach) == {Hex(1, 0)}


def _bfs_lengths(board: Board, start: Hex, enemies: set[Hex]) -> dict[Hex, int]:
    """Référence indépendante : distances en pas, les ennemis arrêtent mais ne se traversent pas."""
    from collections import deque

    dist = {start: 0}
    queue = deque([start])
    while queue:
        cur = queue.popleft()
        if cur != start and cur in enemies:
            continue
        for n in cur.neighbors():
            if n in board.sea and n not in dist:
                dist[n] = dist[cur] + 1
                queue.append(n)
    return dist


def test_paths_are_shortest_on_the_real_5_player_map() -> None:
    """Chemins == distances d'un BFS indépendant : toutes les paires, avec et sans ennemis."""
    import random

    from iraklia.board import load_map

    board = load_map(5)
    sea = sorted(board.sea)
    rng = random.Random(7)
    scenarios = [set(), set(rng.sample(sea, 6)), set(rng.sample(sea, 15))]
    checked = 0
    for enemies in scenarios:
        for start in sea:
            if start in enemies:
                continue
            ref = _bfs_lengths(board, start, enemies)
            for goal in sea:
                if goal == start:
                    continue
                path = path_between(board, start, goal, enemies)
                if goal not in ref:
                    assert path is None
                    continue
                assert path is not None
                assert len(path) - 1 == ref[goal], (start, goal)
                assert all(b in a.neighbors() for a, b in zip(path, path[1:], strict=False))
                assert all(c not in enemies for c in path[1:-1])
                assert len(path) - 1 >= start.distance(goal)
                checked += 1
    assert checked > 5000


def test_reachable_in_gives_shortest_paths_for_long_ranges_too() -> None:
    """Portée 10 (Sylphe) : chaque chemin est un plus court chemin, comme l'A* du serveur."""
    from iraklia.board import load_map

    board = load_map(5)
    start = sorted(board.sea)[len(board.sea) // 2]
    reach = reachable_in(board, start, 10)
    ref = _bfs_lengths(board, start, set())
    assert {c for c, d in ref.items() if 0 < d <= 10} == set(reach)
    assert all(len(path) == ref[cell] for cell, path in reach.items())
