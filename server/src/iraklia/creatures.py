"""Créatures mythologiques : achat sur la piste et effets instantanés.

Acheter une créature = payer sa case (4, 3 ou 2 PO, moins les Temples, minimum 1 PO), puis
appliquer son effet aussitôt ; la carte va à la défausse. Chaque effet a sa propre classe de
paramètres : on voit d'un coup d'œil ce qu'il faut préciser.
"""

from __future__ import annotations

import random
from dataclasses import dataclass, replace

from .cards import CREATURE_SLOT_COSTS, Building, Creature, God
from .cycle import income, shuffled
from .errors import require
from .events import CreatureBought, CreatureEffect, Event, MetropolisCreated, TrackReplaced
from .figurines import (
    ISLAND_FIGURINES,
    FigurineEffect,
    KrakenEffect,
    PolyphemusEffect,
    kraken,
    place_figurine,
    polyphemus,
)
from .hexgrid import Hex
from .movement import MoveFleets, MoveTroops, fleet_group_move, land_troops
from .moves import (
    BASIC_BUILDINGS,
    MAX_FLEETS,
    acting_god,
    finish_buildings,
    fleets_in_play,
    pay,
    place_metropolis,
)
from .queries import figurine_on, owned_islands
from .slots import count, with_building, without
from .state import GameState

SYLPH_CELLS = 10
SPHINX_PRICE = 2
REPLACE_COST = 1  # Zeus : remplacer une créature visible


_Result = tuple[GameState, list[Event]]


# --- paramètres des effets ------------------------------------------------------------------


@dataclass(frozen=True)
class SirenEffect:
    """Retire une flotte adverse isolée ; si la réserve est vide, `take_from` en cède une."""

    target: Hex
    take_from: Hex | None = None


@dataclass(frozen=True)
class PegasusEffect:
    origin: int
    destination: int
    count: int


@dataclass(frozen=True)
class GiantEffect:
    island: int
    slot: int


@dataclass(frozen=True)
class CyclopsEffect:
    island: int
    slot: int
    building: Building
    metropolis_island: int | None = None
    remove: tuple[tuple[int, int], ...] = ()


@dataclass(frozen=True)
class SphinxEffect:
    fleets: tuple[Hex, ...] = ()  # une entrée par flotte revendue
    troops: tuple[int, ...] = ()  # une entrée par troupe revendue (île)
    priests: int = 0
    philosophers: int = 0


@dataclass(frozen=True)
class HarpyEffect:
    island: int


@dataclass(frozen=True)
class GriffinEffect:
    target: int


@dataclass(frozen=True)
class FatesEffect:
    pass


@dataclass(frozen=True)
class SatyrEffect:
    target: int
    metropolis_island: int | None = None  # si ce Philosophe est le 4e


@dataclass(frozen=True)
class DryadEffect:
    target: int


@dataclass(frozen=True)
class SylphEffect:
    """Plusieurs déplacements de flottes totalisant 10 cases au plus."""

    moves: tuple[MoveFleets, ...]


@dataclass(frozen=True)
class ChimeraEffect:
    """Prend `pick` dans la défausse et applique son effet (`effect`)."""

    pick: Creature
    effect: Effect


Effect = (
    SirenEffect
    | PegasusEffect
    | GiantEffect
    | CyclopsEffect
    | SphinxEffect
    | HarpyEffect
    | GriffinEffect
    | FatesEffect
    | SatyrEffect
    | DryadEffect
    | SylphEffect
    | ChimeraEffect
    | FigurineEffect
    | PolyphemusEffect
    | KrakenEffect
)

EFFECT_CREATURE: dict[type, Creature] = {
    SirenEffect: Creature.SIREN,
    PegasusEffect: Creature.PEGASUS,
    GiantEffect: Creature.GIANT,
    CyclopsEffect: Creature.CYCLOPS,
    SphinxEffect: Creature.SPHINX,
    HarpyEffect: Creature.HARPY,
    GriffinEffect: Creature.GRIFFIN,
    FatesEffect: Creature.FATES,
    SatyrEffect: Creature.SATYR,
    DryadEffect: Creature.DRYAD,
    SylphEffect: Creature.SYLPH,
    ChimeraEffect: Creature.CHIMERA,
    PolyphemusEffect: Creature.POLYPHEMUS,
    KrakenEffect: Creature.KRAKEN,
}
FIGURINE_EFFECT_CREATURES = (Creature.MINOTAUR, Creature.MEDUSA, Creature.CHIRON)


@dataclass(frozen=True)
class BuyCreature:
    player: int
    slot: int  # 0, 1 ou 2 : case de la piste (4, 3, 2 PO)
    effect: Effect


@dataclass(frozen=True)
class ReplaceCreature:
    """Zeus : 1 PO, défausse une créature visible et la remplace par la pioche."""

    player: int
    slot: int


# --- achat ----------------------------------------------------------------------------------


def temples(state: GameState, player: int) -> int:
    """Temples du joueur (une Métropole cumule les effets : elle compte aussi comme un Temple)."""
    return sum(
        count(state.buildings[i], Building.TEMPLE) + count(state.buildings[i], Building.METROPOLIS)
        for i in owned_islands(state, player)
    )


def creature_cost(state: GameState, player: int, slot: int) -> int:
    """Prix de la case après réductions de Temple encore disponibles ce tour (minimum 1 PO)."""
    base = CREATURE_SLOT_COSTS[slot]
    available = max(0, temples(state, player) - state.turn.temple_discount_used)
    return max(1, base - available)


def _matches(effect: Effect, creature: Creature) -> bool:
    if isinstance(effect, FigurineEffect):
        return effect.creature is creature and creature in FIGURINE_EFFECT_CREATURES
    return EFFECT_CREATURE.get(type(effect)) is creature


def buy_creature(
    state: GameState, a: BuyCreature, rng: random.Random
) -> tuple[GameState, list[Event]]:
    god = acting_god(state, a.player)
    require(god is not God.APOLLO, "Apollon ne permet pas d'appeler une créature")
    require(0 <= a.slot < len(CREATURE_SLOT_COSTS), "case de piste inconnue")
    creature = state.creature_track[a.slot]
    require(creature is not None, "aucune créature sur cette case")
    assert creature is not None
    require(_matches(a.effect, creature), f"les paramètres fournis ne sont pas ceux de {creature}")
    cost = creature_cost(state, a.player, a.slot)
    used = state.turn.temple_discount_used + (CREATURE_SLOT_COSTS[a.slot] - cost)
    track = list(state.creature_track)
    track[a.slot] = None

    state = pay(state, a.player, cost)
    state = replace(
        state,
        creature_track=tuple(track),
        turn=replace(state.turn, temple_discount_used=used),
    )
    events: list[Event] = [CreatureBought(a.player, creature, a.slot, cost)]
    state, extra = _apply_effect(state, a.player, a.effect, rng)
    # La Chimère se remélange elle-même ; les figurines d'île gardent leur carte en jeu.
    keeps_card = isinstance(a.effect, ChimeraEffect) or creature in ISLAND_FIGURINES
    if not keeps_card:
        state = replace(state, creature_discard=(*state.creature_discard, creature))
    return state, events + extra


def replace_creature(state: GameState, a: ReplaceCreature) -> tuple[GameState, list[Event]]:
    require(acting_god(state, a.player) is God.ZEUS, "seul Zeus remplace une créature")
    require(0 <= a.slot < len(CREATURE_SLOT_COSTS), "case de piste inconnue")
    old = state.creature_track[a.slot]
    require(old is not None, "aucune créature sur cette case")
    assert old is not None
    draw = list(state.creature_draw)
    discard = [*state.creature_discard, old]
    if not draw:
        draw, discard = list(shuffled(discard, random.Random(len(discard)))), []
    new = draw.pop(0) if draw else None
    track = list(state.creature_track)
    track[a.slot] = new
    state = pay(state, a.player, REPLACE_COST)
    state = replace(
        state,
        creature_track=tuple(track),
        creature_draw=tuple(draw),
        creature_discard=tuple(discard),
    )
    return state, [TrackReplaced(a.player, a.slot, old, new)]


def _apply_effect(
    state: GameState, player: int, effect: Effect, rng: random.Random
) -> tuple[GameState, list[Event]]:
    match effect:
        case SirenEffect():
            return _siren(state, player, effect, rng)
        case PegasusEffect():
            return _pegasus(state, player, effect, rng)
        case GiantEffect():
            return _giant(state, player, effect, rng)
        case CyclopsEffect():
            return _cyclops(state, player, effect, rng)
        case SphinxEffect():
            return _sphinx(state, player, effect, rng)
        case HarpyEffect():
            return _harpy(state, player, effect, rng)
        case GriffinEffect():
            return _griffin(state, player, effect, rng)
        case FatesEffect():
            return _fates(state, player, effect, rng)
        case SatyrEffect():
            return _satyr(state, player, effect, rng)
        case DryadEffect():
            return _dryad(state, player, effect, rng)
        case SylphEffect():
            return _sylph(state, player, effect, rng)
        case ChimeraEffect():
            return _chimera(state, player, effect, rng)
        case FigurineEffect():
            return place_figurine(state, player, effect)
        case PolyphemusEffect():
            return polyphemus(state, player, effect)
        case KrakenEffect():  # pragma: no branch  (union d'effets exhaustive)
            return kraken(state, player, effect)


# --- effets ---------------------------------------------------------------------------------


def _note(player: int, creature: Creature, detail: str) -> list[Event]:
    return [CreatureEffect(player, creature, detail)]


def _set_gold(state: GameState, player: int, gold: int) -> GameState:
    players = list(state.players)
    players[player - 1] = replace(players[player - 1], gold=gold)
    return replace(state, players=tuple(players))


def _siren(state: GameState, player: int, e: SirenEffect, _: random.Random) -> _Result:
    target = state.fleets.get(e.target)
    require(target is not None and target[0] != player, "aucune flotte adverse à cet endroit")
    assert target is not None
    require(target[1] == 1, "la flotte visée n'est pas isolée")
    fleets = dict(state.fleets)
    del fleets[e.target]
    if fleets_in_play(state, player) < MAX_FLEETS:
        require(e.take_from is None, "la réserve n'est pas vide : rien à prendre ailleurs")
    else:
        source = fleets.get(e.take_from) if e.take_from is not None else None
        require(source is not None and source[0] == player, "indiquer une flotte à reprendre")
        assert e.take_from is not None and source is not None
        if source[1] == 1:
            del fleets[e.take_from]
        else:
            fleets[e.take_from] = (player, source[1] - 1)
    fleets[e.target] = (player, 1)
    return replace(state, fleets=fleets), _note(
        player, Creature.SIREN, f"flotte prise en {e.target}"
    )


def _protected(state: GameState, island: int) -> None:
    require(figurine_on(state, Creature.CHIRON, island) is None, "Chiron protège cette île")


def _pegasus(state: GameState, player: int, e: PegasusEffect, _: random.Random) -> _Result:
    _protected(state, e.destination)
    state, events = land_troops(state, MoveTroops(player, e.origin, e.destination, e.count))
    return state, events


def _giant(state: GameState, player: int, e: GiantEffect, _: random.Random) -> _Result:
    _protected(state, e.island)
    require(e.island in state.buildings, f"île {e.island} inconnue")
    slots = state.buildings[e.island]
    require(0 <= e.slot < len(slots), "emplacement invalide")
    require(slots[e.slot] is not None, "aucun bâtiment à cet emplacement")
    require(slots[e.slot] is not Building.METROPOLIS, "le Géant ne détruit pas une Métropole")
    buildings = {**state.buildings, e.island: without(slots, e.slot)}
    return replace(state, buildings=buildings), _note(
        player, Creature.GIANT, f"bâtiment détruit sur l'île {e.island}"
    )


def _cyclops(state: GameState, player: int, e: CyclopsEffect, _: random.Random) -> _Result:
    require(state.island_owner.get(e.island) == player, f"l'île {e.island} n'est pas au joueur")
    slots = state.buildings[e.island]
    require(0 <= e.slot < len(slots), "emplacement invalide")
    current = slots[e.slot]
    require(
        current is not None and current is not Building.METROPOLIS,
        "il faut un bâtiment (pas une Métropole) à remplacer",
    )
    require(
        e.building in BASIC_BUILDINGS and e.building is not current,
        "bâtiment de remplacement invalide",
    )
    buildings = {**state.buildings, e.island: with_building(slots, e.slot, e.building)}
    buildings, events = finish_buildings(state, player, buildings, e.metropolis_island, e.remove)
    return replace(state, buildings=buildings), events


def _sphinx(state: GameState, player: int, e: SphinxEffect, _: random.Random) -> _Result:
    sold = len(e.fleets) + len(e.troops) + e.priests + e.philosophers
    require(sold >= 1, "le Sphinx doit racheter au moins un pion")
    me = state.player(player)
    require(0 <= e.priests <= me.priests, "pas assez de Prêtres")
    require(0 <= e.philosophers <= me.philosophers, "pas assez de Philosophes")
    fleets = dict(state.fleets)
    for pos in e.fleets:
        entry = fleets.get(pos)
        require(entry is not None and entry[0] == player, f"pas de flotte du joueur en {pos}")
        assert entry is not None
        if entry[1] == 1:
            del fleets[pos]
        else:
            fleets[pos] = (player, entry[1] - 1)
    troops = dict(state.troops)
    for island in e.troops:
        entry = troops.get(island)
        require(entry is not None and entry[0] == player, f"pas de troupe du joueur sur {island}")
        assert entry is not None
        if entry[1] == 1:
            del troops[island]
        else:
            troops[island] = (player, entry[1] - 1)
    players = list(state.players)
    players[player - 1] = replace(
        me,
        gold=me.gold + SPHINX_PRICE * sold,
        priests=me.priests - e.priests,
        philosophers=me.philosophers - e.philosophers,
    )
    state = replace(state, fleets=fleets, troops=troops, players=tuple(players))
    return state, _note(player, Creature.SPHINX, f"{sold} pion(s) revendus")


def _harpy(state: GameState, player: int, e: HarpyEffect, _: random.Random) -> _Result:
    _protected(state, e.island)
    entry = state.troops.get(e.island)
    require(entry is not None and entry[0] != player, "aucune troupe adverse sur cette île")
    assert entry is not None
    troops = dict(state.troops)
    if entry[1] == 1:
        del troops[e.island]
    else:
        troops[e.island] = (entry[0], entry[1] - 1)
    return replace(state, troops=troops), _note(
        player, Creature.HARPY, f"troupe retirée de {e.island}"
    )


def _griffin(state: GameState, player: int, e: GriffinEffect, _: random.Random) -> _Result:
    require(1 <= e.target <= state.player_count and e.target != player, "cible invalide")
    victim = state.player(e.target)
    loot = victim.gold // 2
    state = _set_gold(state, e.target, victim.gold - loot)
    state = _set_gold(state, player, state.player(player).gold + loot)
    detail = f"{loot} PO volés au joueur {e.target} (fortune : {victim.gold} PO)"
    return state, _note(player, Creature.GRIFFIN, detail)


def _fates(state: GameState, player: int, _e: FatesEffect, _: random.Random) -> _Result:
    gain = income(state, player)
    state = _set_gold(state, player, state.player(player).gold + gain)
    return state, _note(player, Creature.FATES, f"revenus : {gain} PO")


def _satyr(state: GameState, player: int, e: SatyrEffect, _: random.Random) -> _Result:
    require(1 <= e.target <= state.player_count and e.target != player, "cible invalide")
    victim = state.player(e.target)
    require(victim.philosophers >= 1, "cette cible n'a pas de Philosophe")
    me = state.player(player)
    total = me.philosophers + 1
    buildings = state.buildings
    events = _note(player, Creature.SATYR, f"Philosophe volé au joueur {e.target}")
    if total == 4:
        require(e.metropolis_island is not None, "4e Philosophe : indiquer l'île Métropole")
        assert e.metropolis_island is not None
        buildings = place_metropolis(state, player, e.metropolis_island, dict(state.buildings))
        events.append(MetropolisCreated(player, e.metropolis_island))
        total = 0
    else:
        require(e.metropolis_island is None, "pas de Métropole à créer")
    players = list(state.players)
    players[e.target - 1] = replace(victim, philosophers=victim.philosophers - 1)
    players[player - 1] = replace(me, philosophers=total)
    return replace(state, players=tuple(players), buildings=buildings), events


def _dryad(state: GameState, player: int, e: DryadEffect, _: random.Random) -> _Result:
    require(1 <= e.target <= state.player_count and e.target != player, "cible invalide")
    victim = state.player(e.target)
    require(victim.priests >= 1, "cette cible n'a pas de Prêtre")
    me = state.player(player)
    players = list(state.players)
    players[e.target - 1] = replace(victim, priests=victim.priests - 1)
    players[player - 1] = replace(me, priests=me.priests + 1)
    return replace(state, players=tuple(players)), _note(
        player, Creature.DRYAD, f"Prêtre volé au joueur {e.target}"
    )


def _sylph(state: GameState, player: int, e: SylphEffect, _: random.Random) -> _Result:
    require(len(e.moves) >= 1, "au moins un déplacement")
    require(sum(len(m.steps) for m in e.moves) <= SYLPH_CELLS, "10 cases au total")
    events: list[Event] = []
    for index, move in enumerate(e.moves):
        require(move.player == player, "ces flottes ne sont pas au joueur")
        state, moved = fleet_group_move(state, move)
        events += moved
        require(state.battle is None or index == len(e.moves) - 1, "un combat clôt le déplacement")
    return state, events


def _chimera(state: GameState, player: int, e: ChimeraEffect, rng: random.Random) -> _Result:
    require(e.pick is not Creature.CHIMERA, "la Chimère ne s'imite pas elle-même")
    require(e.pick in state.creature_discard, f"{e.pick} n'est pas dans la défausse")
    require(_matches(e.effect, e.pick), "paramètres incompatibles avec la carte")
    discard = list(state.creature_discard)
    discard.remove(e.pick)
    state = replace(state, creature_discard=tuple(discard))
    state, events = _apply_effect(state, player, e.effect, rng)
    # la carte copiée revient dans la défausse, puis défausse et pioche sont remélangées
    on_board = any(f.creature is e.pick for f in state.figurines)
    copied = () if e.pick in state.creature_discard or on_board else (e.pick,)
    pool = (*state.creature_draw, *state.creature_discard, *copied, Creature.CHIMERA)
    draw = shuffled(pool, rng)
    return replace(state, creature_draw=draw, creature_discard=()), events
