"""Déplacements : A* des flottes et accessibilité des armées. Fonctions pures."""

from __future__ import annotations

import heapq
from collections import deque
from collections.abc import Collection, Iterable

from .board import Board
from .hexgrid import Hex


def find_path(
    board: Board, start: Hex, goal: Hex, enemy_fleets: Collection[Hex] = ()
) -> list[Hex] | None:
    """Plus court chemin de `start` à `goal` en mer (extrémités incluses), ou None.

    Les flottes ennemies sont des murs, sauf sur la case d'arrivée : on peut s'arrêter sur un
    ennemi (combat) mais jamais le traverser.
    """
    if start not in board.sea or goal not in board.sea:
        return None
    walls = set(enemy_fleets) - {goal}
    if start in walls:
        return None
    best = {start: 0}
    parent: dict[Hex, Hex] = {}
    queue: list[tuple[int, int, Hex]] = [(start.distance(goal), 0, start)]
    while queue:
        _, g, cur = heapq.heappop(queue)
        if cur == goal:
            path = [cur]
            while path[-1] in parent:
                path.append(parent[path[-1]])
            return path[::-1]
        if g > best[cur]:
            continue
        for nxt in cur.neighbors():
            if nxt not in board.sea or nxt in walls or g + 1 >= best.get(nxt, 1 << 30):
                continue
            best[nxt] = g + 1
            parent[nxt] = cur
            heapq.heappush(queue, (g + 1 + nxt.distance(goal), g + 1, nxt))
    return None


def reachable_in(
    board: Board,
    start: Hex,
    max_steps: int,
    enemy_fleets: Collection[Hex] = (),
    blocked: Collection[Hex] = (),
) -> dict[Hex, list[Hex]]:
    """Cases de mer atteignables en `max_steps` pas au plus, avec un plus court chemin pour chacune
    (départ exclu, arrivée incluse : une case à 3 pas a 3 éléments).

    Mêmes règles que `find_path` : une flotte ennemie arrête le mouvement (on peut y entrer, pas la
    traverser). `blocked` (par exemple la case du Kraken) est infranchissable. Sert à guider le
    joueur dans le client ; le client a la même fonction (client/src/pathfinding.hpp).
    """
    if start not in board.sea:
        return {}
    enemies = set(enemy_fleets)
    walls = set(blocked)
    paths: dict[Hex, list[Hex]] = {start: []}  # chemins : départ exclu, arrivée incluse
    queue = deque([start])
    while queue:
        cur = queue.popleft()
        if len(paths[cur]) >= max_steps or (cur in enemies and cur != start):
            continue
        for nxt in cur.neighbors():
            if nxt in board.sea and nxt not in walls and nxt not in paths:
                paths[nxt] = [*paths[cur], nxt]
                queue.append(nxt)
    del paths[start]
    return paths


def army_destinations(board: Board, own_fleets: Iterable[Hex], from_island: int) -> set[int]:
    """Îles atteignables par une armée de `from_island` via une chaîne de ses flottes.

    Une flotte adjacente à l'île de départ amorce la chaîne ; les flottes voisines se
    prolongent ; toute île adjacente à une flotte de la chaîne est atteignable.
    """
    fleets = set(own_fleets) & board.sea
    start_tiles = board.islands[from_island].tiles
    chain = deque(f for f in fleets if any(n in start_tiles for n in f.neighbors()))
    seen = set(chain)
    reachable: set[int] = set()
    while chain:
        cur = chain.popleft()
        for n in cur.neighbors():
            if n in board.land:
                reachable.add(board.land[n])
            elif n in fleets and n not in seen:
                seen.add(n)
                chain.append(n)
    reachable.discard(from_island)
    return reachable
