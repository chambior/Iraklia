"""Actions des dieux : recruter et construire (déplacements, combats, créatures : à venir).

Chaque fonction valide l'action puis renvoie un nouvel état ; en cas d'illégalité elle lève
`IllegalAction` avant d'avoir produit quoi que ce soit.
"""

from __future__ import annotations

from dataclasses import dataclass, replace

from .cards import Building, God
from .errors import require
from .events import Built, Event, MetropolisCreated, Recruited
from .hexgrid import Hex
from .state import GameState, Phase, TurnState

FLEET_PRICES = (0, 1, 2, 3)
TROOP_PRICES = (0, 2, 3, 4)
PRIEST_PRICES = (0, 4)
PHILOSOPHER_PRICES = (0, 4)
MAX_FLEETS = 8
MAX_TROOPS = 8
BUILD_COST = 2
PRIEST_POOL = 16

GOD_BUILDING: dict[God, Building] = {
    God.POSEIDON: Building.PORT,
    God.ARES: Building.FORTRESS,
    God.ZEUS: Building.TEMPLE,
    God.ATHENA: Building.UNIVERSITY,
}
BASIC_BUILDINGS = tuple(GOD_BUILDING.values())


@dataclass(frozen=True)
class RecruitFleets:
    """Poséidon : une flotte par case de mer indiquée (adjacente à une île du joueur)."""

    player: int
    seas: tuple[Hex, ...]


@dataclass(frozen=True)
class RecruitTroops:
    """Arès : une troupe par île indiquée (île du joueur)."""

    player: int
    islands: tuple[int, ...]


@dataclass(frozen=True)
class RecruitPriests:
    player: int
    count: int = 1


@dataclass(frozen=True)
class RecruitPhilosophers:
    """Athéna. Chaque 4e Philosophe se change en Métropole : une île à indiquer par Métropole."""

    player: int
    count: int = 1
    metropolis_islands: tuple[int, ...] = ()


@dataclass(frozen=True)
class Build:
    """Construire le bâtiment du dieu (2 PO). Si les 4 types sont réunis, une Métropole se crée
    sur `metropolis_island`."""

    player: int
    island: int
    metropolis_island: int | None = None


# --- utilitaires --------------------------------------------------------------------------


def acting_god(state: GameState, player: int) -> God:
    require(state.phase is Phase.ACTIONS, "ce n'est pas la phase d'actions")
    expected, god = state.action_order[state.action_cursor]
    require(player == expected, f"c'est au joueur {expected} de jouer")
    return god


def fleets_in_play(state: GameState, player: int) -> int:
    return sum(n for owner, n in state.fleets.values() if owner == player)


def troops_in_play(state: GameState, player: int) -> int:
    return sum(n for owner, n in state.troops.values() if owner == player)


def _price(prices: tuple[int, ...], already: int, count: int) -> int:
    require(count >= 1, "il faut recruter au moins une unité")
    require(already + count <= len(prices), "trop d'unités recrutées ce tour")
    return sum(prices[already : already + count])


def _pay(state: GameState, player: int, cost: int) -> GameState:
    p = state.player(player)
    require(cost <= p.gold, "pas assez de PO")
    players = list(state.players)
    players[player - 1] = replace(p, gold=p.gold - cost)
    return replace(state, players=tuple(players))


def slot_cost(building: Building, island_size: int) -> int:
    """Emplacements occupés : 1 par bâtiment ; la Métropole en prend 2 (1 si l'île a une case)."""
    if building is Building.METROPOLIS:
        return 1 if island_size == 1 else 2
    return 1


def slots_used(buildings: tuple[Building, ...], island_size: int) -> int:
    return sum(slot_cost(b, island_size) for b in buildings)


def _recruited(state: GameState, count: int) -> TurnState:
    return replace(state.turn, recruited=state.turn.recruited + count)


def _owned_islands(state: GameState, player: int) -> list[int]:
    return [i for i, owner in state.island_owner.items() if owner == player]


# --- recruter -----------------------------------------------------------------------------


def recruit_fleets(state: GameState, a: RecruitFleets) -> tuple[GameState, list[Event]]:
    require(acting_god(state, a.player) is God.POSEIDON, "seul Poséidon recrute des flottes")
    cost = _price(FLEET_PRICES, state.turn.recruited, len(a.seas))
    require(fleets_in_play(state, a.player) + len(a.seas) <= MAX_FLEETS, "8 flottes au maximum")
    fleets = dict(state.fleets)
    for pos in a.seas:
        require(pos in state.board.sea, f"{pos} n'est pas une case de mer")
        near_own_island = any(
            n in state.board.land and state.island_owner.get(state.board.land[n]) == a.player
            for n in pos.neighbors()
        )
        require(near_own_island, f"{pos} n'est pas voisine d'une île du joueur")
        owner, count = fleets.get(pos, (a.player, 0))
        require(owner == a.player, f"{pos} est occupée par des flottes adverses")
        fleets[pos] = (a.player, count + 1)
    state = _pay(state, a.player, cost)
    state = replace(state, fleets=fleets, turn=_recruited(state, len(a.seas)))
    return state, [Recruited(a.player, "fleet", len(a.seas), cost)]


def recruit_troops(state: GameState, a: RecruitTroops) -> tuple[GameState, list[Event]]:
    require(acting_god(state, a.player) is God.ARES, "seul Arès recrute des troupes")
    cost = _price(TROOP_PRICES, state.turn.recruited, len(a.islands))
    require(troops_in_play(state, a.player) + len(a.islands) <= MAX_TROOPS, "8 troupes au maximum")
    troops = dict(state.troops)
    for island in a.islands:
        require(state.island_owner.get(island) == a.player, f"l'île {island} n'est pas au joueur")
        owner, count = troops.get(island, (a.player, 0))
        require(owner == a.player, f"l'île {island} porte des troupes adverses")
        troops[island] = (a.player, count + 1)
    state = _pay(state, a.player, cost)
    state = replace(
        state,
        troops=troops,
        turn=_recruited(state, len(a.islands)),
    )
    return state, [Recruited(a.player, "troop", len(a.islands), cost)]


def recruit_priests(state: GameState, a: RecruitPriests) -> tuple[GameState, list[Event]]:
    require(acting_god(state, a.player) is God.ZEUS, "seul Zeus donne des Prêtres")
    cost = _price(PRIEST_PRICES, state.turn.recruited, a.count)
    require(sum(p.priests for p in state.players) + a.count <= PRIEST_POOL, "plus de Prêtres")
    state = _pay(state, a.player, cost)
    players = list(state.players)
    me = players[a.player - 1]
    players[a.player - 1] = replace(me, priests=me.priests + a.count)
    state = replace(
        state,
        players=tuple(players),
        turn=_recruited(state, a.count),
    )
    return state, [Recruited(a.player, "priest", a.count, cost)]


def recruit_philosophers(state: GameState, a: RecruitPhilosophers) -> tuple[GameState, list[Event]]:
    require(acting_god(state, a.player) is God.ATHENA, "seule Athéna donne des Philosophes")
    cost = _price(PHILOSOPHER_PRICES, state.turn.recruited, a.count)
    total = state.player(a.player).philosophers + a.count
    triggers = total // 4  # chaque 4e Philosophe est défaussé contre une Métropole
    require(
        len(a.metropolis_islands) == triggers,
        f"{triggers} Métropole(s) à placer : une île à indiquer pour chacune",
    )
    buildings = dict(state.buildings)
    for island in a.metropolis_islands:
        buildings = place_metropolis(state, a.player, island, buildings)
    state = _pay(state, a.player, cost)
    players = list(state.players)
    players[a.player - 1] = replace(players[a.player - 1], philosophers=total % 4)
    state = replace(
        state,
        players=tuple(players),
        buildings=buildings,
        turn=_recruited(state, a.count),
    )
    events: list[Event] = [Recruited(a.player, "philosopher", a.count, cost)]
    events += [MetropolisCreated(a.player, i) for i in a.metropolis_islands]
    return state, events


# --- construire ---------------------------------------------------------------------------


def place_metropolis(
    state: GameState,
    player: int,
    island: int,
    buildings: dict[int, tuple[Building, ...]],
) -> dict[int, tuple[Building, ...]]:
    """Ajoute une Métropole sur `island` (copie des bâtiments, l'état n'est pas modifié).

    La Métropole occupe 2 emplacements (1 sur une île d'une case). S'il n'y a pas la place, des
    bâtiments sont détruits (les premiers de la liste) jusqu'à ce qu'elle tienne. Si l'île a
    déjà une Métropole : on doit choisir une autre île du joueur sans Métropole ; s'il n'y en a pas,
    la nouvelle « écrase » l'ancienne et rien ne change.
    """
    require(state.island_owner.get(island) == player, f"l'île {island} n'est pas au joueur")
    current = list(buildings[island])
    if Building.METROPOLIS in current:
        free_choice = [
            i for i in _owned_islands(state, player) if Building.METROPOLIS not in buildings[i]
        ]
        require(not free_choice, "il faut choisir une île sans Métropole")
        return buildings
    size = state.board.islands[island].size
    need = slot_cost(Building.METROPOLIS, size)
    while size - slots_used(tuple(current), size) < need:
        current.pop(0)
    current.append(Building.METROPOLIS)
    return {**buildings, island: tuple(current)}


def build(state: GameState, a: Build) -> tuple[GameState, list[Event]]:
    god = acting_god(state, a.player)
    require(god in GOD_BUILDING, "ce dieu ne permet pas de construire")
    building = GOD_BUILDING[god]
    require(state.island_owner.get(a.island) == a.player, f"l'île {a.island} n'est pas au joueur")
    size = state.board.islands[a.island].size
    require(
        size - slots_used(state.buildings[a.island], size) >= slot_cost(building, size),
        "plus d'emplacement libre sur cette île",
    )
    buildings = {**state.buildings, a.island: (*state.buildings[a.island], building)}
    events: list[Event] = [Built(a.player, a.island, building, BUILD_COST)]

    owned = _owned_islands(state, a.player)
    if all(any(b in buildings[i] for i in owned) for b in BASIC_BUILDINGS):
        require(
            a.metropolis_island is not None, "4 bâtiments réunis : indiquer l'île de la Métropole"
        )
        assert a.metropolis_island is not None
        for b in (
            BASIC_BUILDINGS
        ):  # un bâtiment de chaque type est retiré, en commençant par l'île choisie
            source = sorted(
                (i for i in owned if b in buildings[i]),
                key=lambda i: (i != a.metropolis_island, i),
            )[0]
            kept = list(buildings[source])
            kept.remove(b)
            buildings[source] = tuple(kept)
        buildings = place_metropolis(state, a.player, a.metropolis_island, buildings)
        events.append(MetropolisCreated(a.player, a.metropolis_island))

    state = _pay(state, a.player, BUILD_COST)
    return replace(state, buildings=buildings), events
