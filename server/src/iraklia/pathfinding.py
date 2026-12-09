"""Déplacements : portée des flottes (recherche en largeur) et accessibilité des armées.

Fonctions pures. Le plateau est petit (quelques centaines de cases de mer) : un parcours complet
coûte quelques millisecondes, donc pas d'A* ; la recherche en largeur donne des plus courts chemins.
"""

from __future__ import annotations

from collections import deque
from collections.abc import Collection, Iterable

from .board import Board
from .hexgrid import Hex


def reachable_in(
    board: Board,
    start: Hex,
    max_steps: int,
    enemy_fleets: Collection[Hex] = (),
    blocked: Collection[Hex] = (),
) -> dict[Hex, list[Hex]]:
    """Cases de mer atteignables en `max_steps` pas au plus, avec un plus court chemin pour chacune
    (départ exclu, arrivée incluse : une case à 3 pas a 3 éléments).

    Une flotte ennemie arrête le mouvement (on peut y entrer, pas la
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
