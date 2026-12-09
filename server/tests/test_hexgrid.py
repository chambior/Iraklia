from iraklia.hexgrid import Hex


def test_six_distinct_neighbors_at_distance_one() -> None:
    h = Hex(5, 5)
    n = h.neighbors()
    assert len(set(n)) == 6
    assert all(h.distance(x) == 1 for x in n)


def test_neighbor_relation_is_symmetric() -> None:
    h = Hex(3, 4)
    assert all(h in n.neighbors() for n in h.neighbors())


def test_distance_uses_diagonal() -> None:
    assert Hex(0, 0).distance(Hex(3, 3)) == 3  # diagonale (1,1)
    assert Hex(0, 0).distance(Hex(3, -3)) == 6  # l'autre diagonale n'est pas un voisinage
    assert Hex(2, 2).distance(Hex(2, 2)) == 0


def test_distance_matches_bfs() -> None:
    origin = Hex(0, 0)
    frontier = {origin}
    seen = {origin}
    for d in range(1, 5):
        frontier = {n for h in frontier for n in h.neighbors()} - seen
        seen |= frontier
        assert all(origin.distance(h) == d for h in frontier)
