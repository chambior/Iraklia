"""Actions des dieux : recruter et construire (déplacements, combats, créatures : à venir).

Chaque fonction valide l'action puis renvoie un nouvel état ; en cas d'illégalité elle lève
`IllegalAction` avant d'avoir produit quoi que ce soit.
"""

from __future__ import annotations

from dataclasses import dataclass, replace

from .cards import Building, God
from .errors import require
from .events import BattleStarted, Built, Event, MetropolisCreated, Recruited
from .hexgrid import Hex
from .queries import forbidden_sea, owned_islands
from .slots import Slots, has_metropolis, is_free, with_building, with_metropolis, without
from .state import Battle, GameState, Phase, TurnState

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
    """Construire le bâtiment du dieu (2 PO) sur un emplacement libre.

    Si les 4 types sont réunis, une Métropole se crée sur `metropolis_island` et un bâtiment de
    chaque type est retiré ; `remove` (4 couples île/emplacement) précise lesquels quand un type
    existe en plusieurs exemplaires."""

    player: int
    island: int
    slot: int
    metropolis_island: int | None = None
    remove: tuple[tuple[int, int], ...] = ()


# --- utilitaires --------------------------------------------------------------------------


def acting_god(state: GameState, player: int, *, during_battle: bool = False) -> God:
    require(state.phase is Phase.ACTIONS, "ce n'est pas la phase d'actions")
    require(during_battle or state.battle is None, "un combat est en cours")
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


def pay(state: GameState, player: int, cost: int) -> GameState:
    p = state.player(player)
    require(cost <= p.gold, "pas assez de PO")
    players = list(state.players)
    players[player - 1] = replace(p, gold=p.gold - cost)
    return replace(state, players=tuple(players))


def _recruited(state: GameState, count: int) -> TurnState:
    return replace(state.turn, recruited=state.turn.recruited + count)


# --- recruter -----------------------------------------------------------------------------


def recruit_fleets(state: GameState, a: RecruitFleets) -> tuple[GameState, list[Event]]:
    require(acting_god(state, a.player) is God.POSEIDON, "seul Poséidon recrute des flottes")
    cost = _price(FLEET_PRICES, state.turn.recruited, len(a.seas))
    require(fleets_in_play(state, a.player) + len(a.seas) <= MAX_FLEETS, "8 flottes au maximum")
    fleets = dict(state.fleets)
    battle: Battle | None = None
    for pos in a.seas:
        require(pos in state.board.sea, f"{pos} n'est pas une case de mer")
        require(not forbidden_sea(state, pos), f"aucune flotte ne peut accoster en {pos}")
        near_own_island = any(
            n in state.board.land and state.island_owner.get(state.board.land[n]) == a.player
            for n in pos.neighbors()
        )
        require(near_own_island, f"{pos} n'est pas voisine d'une île du joueur")
        owner, count = fleets.get(pos, (a.player, 0))
        if owner != a.player:
            # Recruter sur une mer occupée par un adversaire : toutes les flottes recrutées arrivent
            # ensemble sur cette case et l'attaquent (une seule case par action dans ce cas).
            require(len(set(a.seas)) == 1, "on n'attaque qu'une case à la fois en recrutant")
            battle = Battle("sea", pos, a.player, len(a.seas), owner)
            continue
        fleets[pos] = (a.player, count + 1)
    state = pay(state, a.player, cost)
    state = replace(state, fleets=fleets, battle=battle, turn=_recruited(state, len(a.seas)))
    events: list[Event] = [Recruited(a.player, "fleet", len(a.seas), cost)]
    if battle is not None:
        events.append(
            BattleStarted("sea", battle.where, a.player, battle.attackers, battle.defender)
        )
    return state, events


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
    state = pay(state, a.player, cost)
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
    state = pay(state, a.player, cost)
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
    state = pay(state, a.player, cost)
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
    state: GameState, player: int, island: int, buildings: dict[int, Slots]
) -> dict[int, Slots]:
    """Ajoute une Métropole sur `island` (copie des bâtiments, l'état n'est pas modifié).

    Elle écrase les emplacements 0 et 1 de l'île (seul le 0 sur une île d'une case). Si l'île a
    déjà une Métropole : on doit choisir une autre île du joueur sans Métropole ; s'il n'y en a pas,
    la nouvelle « écrase » l'ancienne et rien ne change.
    """
    require(state.island_owner.get(island) == player, f"l'île {island} n'est pas au joueur")
    if has_metropolis(buildings[island]):
        free_choice = [i for i in owned_islands(state, player) if not has_metropolis(buildings[i])]
        require(not free_choice, "il faut choisir une île sans Métropole")
        return buildings
    return {**buildings, island: with_metropolis(buildings[island])}


def _buildings_to_remove(
    state: GameState,
    player: int,
    buildings: dict[int, Slots],
    chosen: tuple[tuple[int, int], ...],
) -> list[tuple[int, int]]:
    """Un bâtiment de chaque type à retirer pour une Métropole économique : (île, emplacement)."""
    owned = owned_islands(state, player)
    sites = {
        kind: [(i, s) for i in owned for s, b in enumerate(buildings[i]) if b is kind]
        for kind in BASIC_BUILDINGS
    }
    if chosen:
        require(len(chosen) == len(BASIC_BUILDINGS), "il faut indiquer 4 bâtiments, un par type")
        kinds = []
        for i, s in chosen:
            require(i in owned and 0 <= s < len(buildings[i]), f"emplacement {(i, s)} invalide")
            require(buildings[i][s] in BASIC_BUILDINGS, f"aucun bâtiment à retirer en {(i, s)}")
            kinds.append(buildings[i][s])
        require(set(kinds) == set(BASIC_BUILDINGS), "il faut un bâtiment de chaque type")
        return list(chosen)
    require(
        all(len(found) == 1 for found in sites.values()),
        "plusieurs bâtiments d'un même type : indiquer lesquels retirer",
    )
    return [found[0] for found in sites.values()]


def build(state: GameState, a: Build) -> tuple[GameState, list[Event]]:
    god = acting_god(state, a.player)
    require(god in GOD_BUILDING, "ce dieu ne permet pas de construire")
    building = GOD_BUILDING[god]
    require(state.island_owner.get(a.island) == a.player, f"l'île {a.island} n'est pas au joueur")
    require(is_free(state.buildings[a.island], a.slot), "cet emplacement n'est pas libre")
    buildings = {
        **state.buildings,
        a.island: with_building(state.buildings[a.island], a.slot, building),
    }
    events: list[Event] = [Built(a.player, a.island, a.slot, building, BUILD_COST)]
    buildings, extra = finish_buildings(state, a.player, buildings, a.metropolis_island, a.remove)
    events += extra

    state = pay(state, a.player, BUILD_COST)
    return replace(state, buildings=buildings), events


def finish_buildings(
    state: GameState,
    player: int,
    buildings: dict[int, Slots],
    metropolis_island: int | None,
    remove: tuple[tuple[int, int], ...],
) -> tuple[dict[int, Slots], list[Event]]:
    """Si les 4 types sont réunis, les remplace par une Métropole sur `metropolis_island`.

    `buildings` est la disposition déjà modifiée ; `state` sert à connaître les îles du joueur."""
    owned = owned_islands(state, player)
    complete = all(any(kind in buildings[i] for i in owned) for kind in BASIC_BUILDINGS)
    if not complete:
        require(not remove, "aucune Métropole à créer : rien à retirer")
        return buildings, []
    require(metropolis_island is not None, "4 bâtiments réunis : indiquer l'île Métropole")
    assert metropolis_island is not None
    buildings = dict(buildings)
    for island, slot in _buildings_to_remove(state, player, buildings, remove):
        buildings[island] = without(buildings[island], slot)
    buildings = place_metropolis(state, player, metropolis_island, buildings)
    return buildings, [MetropolisCreated(player, metropolis_island)]
