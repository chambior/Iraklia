"""Moteur de jeu : `apply(state, action, rng) -> (state, events)`.

Pur et sans I/O. Une action illégale lève `IllegalAction` et ne change rien.
Périmètre actuel : cycle complet (créatures, dieux, revenus), offrandes, fin de cycle, Apollon,
victoire. Les actions des autres dieux (recruter, construire, déplacer, combattre, créatures)
viendront ensuite : pour l'instant leur tour se termine par `EndTurn`.
"""

from __future__ import annotations

import random
from dataclasses import dataclass, replace

from .board import Board
from .cards import ALL_CREATURES, STARTING_GOLD, God
from .combat import Retreat, Stand, retreat, run_assaults, stand
from .creatures import BuyCreature, ReplaceCreature, buy_creature, replace_creature
from .cycle import arrange_gods, income, refresh_creatures, shuffled
from .errors import IllegalAction, require
from .events import (
    ActionsStarted,
    ApolloIncome,
    BidDisplaced,
    BidPlaced,
    CycleStarted,
    Event,
    GameWon,
    IncomeReceived,
    OfferingsPaid,
    TurnEnded,
)
from .figurines import release_figurines
from .movement import FleetStep, MoveFleets, MoveTroops, move_fleets, move_troops
from .moves import (
    Build,
    RecruitFleets,
    RecruitPhilosophers,
    RecruitPriests,
    RecruitTroops,
    acting_god,
    build,
    recruit_fleets,
    recruit_philosophers,
    recruit_priests,
    recruit_troops,
)
from .queries import metropolis_count
from .slots import empty_slots
from .state import Bid, GameState, Phase, PlayerState, TurnState


@dataclass(frozen=True)
class PlaceBid:
    """Miser sur un dieu (amount ignoré, et doit valoir 0, pour Apollon qui est gratuit)."""

    player: int
    god: God
    amount: int = 0


@dataclass(frozen=True)
class EndTurn:
    """Terminer son tour d'actions. Le premier joueur d'Apollon indique l'île à bénir."""

    player: int
    apollo_island: int | None = None


Action = (
    PlaceBid
    | EndTurn
    | RecruitFleets
    | RecruitTroops
    | RecruitPriests
    | RecruitPhilosophers
    | Build
    | MoveFleets
    | MoveTroops
    | Retreat
    | Stand
    | BuyCreature
    | ReplaceCreature
)


# Plateau d'origine : cases 1 à 10 + case « +10 » (marqueur territoire) = 20 au maximum.
MAX_BID = 20


def offering_cost(player: PlayerState, amount: int) -> int:
    """PO réellement payés pour une offrande : −1 par Prêtre, mais jamais moins de 1."""
    return max(1, amount - player.priests)


def offerings_cost(player: PlayerState, amounts: list[int]) -> int:
    """Coût total des offrandes d'un joueur (Apollon exclu).

    Avec une seule offrande, c'est `offering_cost`. À 2 joueurs, un joueur en fait deux et les
    Prêtres économisent PO sur la *totalité* des offrandes (livret p. 6), sans descendre sous
    1 PO par offrande.
    """
    if not amounts:
        return 0
    return max(len(amounts), sum(amounts) - player.priests)


def new_game(board: Board, rng: random.Random) -> tuple[GameState, list[Event]]:
    """Crée la partie et lance le premier cycle."""
    count = board.players
    require(count >= 2, "il faut au moins 2 joueurs")
    owner = {i.id: i.owner for i in board.islands.values()}
    for player, island in board.armies:
        owner[island] = player
    state = GameState(
        board=board,
        players=tuple(PlayerState(p, STARTING_GOLD) for p in range(1, count + 1)),
        island_owner=owner,
        buildings={i: empty_slots(isl.size) for i, isl in board.islands.items()},
        extra_prosperity={},
        fleets={pos: (player, 1) for player, pos in board.fleets},
        troops={island: (player, 1) for player, island in board.armies},
        cycle=0,
        phase=Phase.OFFERINGS,
        turn_order=(),
        creature_track=(None, None, None),
        creature_draw=shuffled(ALL_CREATURES, rng),
        creature_discard=(),
        gods_visible=(),
        gods_hidden=(),
    )
    # À 2 joueurs, chacun a deux pions Offrande : 4 places dans l'ordre du tour, tirées au sort.
    pawns = list(range(1, count + 1)) * (2 if count == 2 else 1)
    return _begin_cycle(state, shuffled(pawns, rng), rng)


def _begin_cycle(
    state: GameState, turn_order: tuple[int, ...], rng: random.Random
) -> tuple[GameState, list[Event]]:
    state = replace(state, cycle=state.cycle + 1)
    state = refresh_creatures(state, rng)
    visible, hidden = arrange_gods(
        state.cycle, state.player_count, state.gods_visible, state.gods_hidden, rng
    )
    events: list[Event] = []
    players = list(state.players)
    for index, player in enumerate(players):
        gain = income(state, player.id)
        players[index] = replace(player, gold=player.gold + gain)
        events.append(IncomeReceived(player.id, gain))
    state = replace(
        state,
        players=tuple(players),
        phase=Phase.OFFERINGS,
        turn_order=turn_order,
        gods_visible=visible,
        gods_hidden=hidden,
        bids={},
        apollo_order=(),
        bid_cursor=0,
        displaced=None,
        action_order=(),
        action_cursor=0,
    )
    started = CycleStarted(state.cycle, turn_order, visible, state.creature_track)
    return state, [started, *events]


def apply(state: GameState, action: Action, rng: random.Random) -> tuple[GameState, list[Event]]:
    require(state.phase is not Phase.FINISHED, "la partie est terminée")
    match action:
        case PlaceBid():
            return _place_bid(state, action)
        case EndTurn():
            return _end_turn(state, action, rng)
        case RecruitFleets():
            return _fight_if_needed(*recruit_fleets(state, action), rng)
        case RecruitTroops():
            return recruit_troops(state, action)
        case RecruitPriests():
            return recruit_priests(state, action)
        case RecruitPhilosophers():
            return recruit_philosophers(state, action)
        case Build():
            return build(state, action)
        case MoveFleets():
            return _fight_if_needed(*move_fleets(state, action), rng)
        case MoveTroops():
            return _fight_if_needed(*move_troops(state, action), rng)
        case Retreat():
            return retreat(state, action)
        case Stand():
            return stand(state, action, rng)
        case BuyCreature():
            return _fight_if_needed(*buy_creature(state, action, rng), rng)
        case ReplaceCreature():  # pragma: no branch  (union d'actions exhaustive)
            return replace_creature(state, action)


def _fight_if_needed(
    state: GameState, events: list[Event], rng: random.Random
) -> tuple[GameState, list[Event]]:
    """Un déplacement qui entre chez un adversaire ouvre un combat : le premier assaut se joue."""
    if state.battle is None:
        return state, events
    state, fight = run_assaults(state, rng)
    return state, events + fight


# --- offrandes ---------------------------------------------------------------------------


def _place_bid(state: GameState, a: PlaceBid) -> tuple[GameState, list[Event]]:
    require(state.phase is Phase.OFFERINGS, "ce n'est pas la phase d'offrandes")
    require(a.god is God.APOLLO or a.god in state.gods_visible, "dieu indisponible ce cycle")

    if state.displaced is not None:
        expected, lost_god, _ = state.displaced
        require(a.god is not lost_god, "le joueur délogé doit miser sur un autre dieu")
    else:
        expected = state.turn_order[state.bid_cursor]
    require(a.player == expected, f"c'est au joueur {expected} de miser")

    player = state.player(a.player)
    knocked: Bid | None = None
    if a.god is God.APOLLO:
        require(a.amount == 0, "Apollon ne demande aucune offrande")
    else:
        require(a.amount >= 1, "une offrande vaut au moins 1")
        require(a.amount <= MAX_BID, f"une offrande vaut au plus {MAX_BID}")
        knocked = state.bids.get(a.god)
        require(
            knocked is None or a.amount > knocked.amount,
            "il faut surenchérir sur l'offrande en cours",
        )
        # Toutes les offrandes du joueur doivent rester payables (une seule, sauf à 2 joueurs).
        others = [
            b.amount for g, b in state.bids.items() if b.player == a.player and g is not a.god
        ]
        require(
            offerings_cost(player, [*others, a.amount]) <= player.gold,
            "offrandes supérieures à ce que le joueur peut payer",
        )

    events: list[Event] = [BidPlaced(a.player, a.god, a.amount)]
    bids = dict(state.bids)
    apollo_order = state.apollo_order
    if a.god is God.APOLLO:
        apollo_order = (*apollo_order, a.player)
    else:
        bids[a.god] = Bid(a.player, a.amount)
    displaced = None
    if knocked is not None:
        displaced = (knocked.player, a.god, knocked.amount)
        events.append(BidDisplaced(knocked.player, a.god))

    cursor = state.bid_cursor + (0 if state.displaced is not None else 1)
    state = replace(
        state, bids=bids, apollo_order=apollo_order, bid_cursor=cursor, displaced=displaced
    )
    if displaced is None and cursor == len(state.turn_order):
        state, closing = _close_offerings(state)
        events += closing
    return state, events


def _close_offerings(state: GameState) -> tuple[GameState, list[Event]]:
    payments: list[tuple[int, int]] = []
    players = list(state.players)
    amounts: dict[int, list[int]] = {}
    for bid in state.bids.values():  # un joueur paie le total de ses offrandes d'un seul coup
        amounts.setdefault(bid.player, []).append(bid.amount)
    for player_id, paid in amounts.items():
        cost = offerings_cost(players[player_id - 1], paid)
        players[player_id - 1] = replace(
            players[player_id - 1], gold=players[player_id - 1].gold - cost
        )
        payments.append((player_id, cost))
    order = tuple((state.bids[g].player, g) for g in state.gods_visible if g in state.bids)
    order += tuple((p, God.APOLLO) for p in state.apollo_order)
    state = replace(state, players=tuple(players), phase=Phase.ACTIONS, action_order=order)
    state = release_figurines(state, order[0][0])
    return state, [OfferingsPaid(tuple(payments)), ActionsStarted(order)]


# --- actions et fin de cycle -------------------------------------------------------------


def _end_turn(state: GameState, a: EndTurn, rng: random.Random) -> tuple[GameState, list[Event]]:
    require(state.phase is Phase.ACTIONS, "ce n'est pas la phase d'actions")
    god = acting_god(state, a.player)

    events: list[Event] = []
    if god is God.APOLLO:
        state, events = _apollo_income(state, a)
    else:
        require(a.apollo_island is None, "île d'Apollon sans Apollon")
    events.append(TurnEnded(a.player))

    state = replace(state, action_cursor=state.action_cursor + 1, turn=TurnState())
    if state.action_cursor == len(state.action_order):
        state, closing = _end_cycle(state, rng)
        events += closing
    else:
        state = release_figurines(state, state.action_order[state.action_cursor][0])
    return state, events


def _apollo_income(state: GameState, a: EndTurn) -> tuple[GameState, list[Event]]:
    owned = [i for i, owner in state.island_owner.items() if owner == a.player]
    first_entry = next(i for i, (_, g) in enumerate(state.action_order) if g is God.APOLLO)
    first = first_entry == state.action_cursor  # seul le premier pion Apollon gagne le marqueur
    if first and owned:
        require(
            a.apollo_island in owned, "le premier joueur d'Apollon doit choisir l'une de ses îles"
        )
    else:
        require(a.apollo_island is None, "pas de marqueur de prospérité pour ce joueur")
    amount = 4 if len(owned) == 1 else 1
    player = state.player(a.player)
    players = list(state.players)
    players[a.player - 1] = replace(player, gold=player.gold + amount)
    extra = dict(state.extra_prosperity)
    if a.apollo_island is not None:
        extra[a.apollo_island] = extra.get(a.apollo_island, 0) + 1
    state = replace(state, players=tuple(players), extra_prosperity=extra)
    return state, [ApolloIncome(a.player, amount, a.apollo_island)]


def _end_cycle(state: GameState, rng: random.Random) -> tuple[GameState, list[Event]]:
    target = 3 if state.player_count == 2 else 2
    finalists = [p.id for p in state.players if metropolis_count(state, p.id) >= target]
    if finalists:
        richest = max(state.player(p).gold for p in finalists)
        winners = tuple(p for p in finalists if state.player(p).gold == richest)
        return replace(state, phase=Phase.FINISHED, winners=winners), [GameWon(winners)]
    # Le dernier à avoir joué ouvre les offrandes du cycle suivant.
    next_order = tuple(player for player, _ in reversed(state.action_order))
    return _begin_cycle(state, next_order, rng)


__all__ = [
    "Action",
    "BuyCreature",
    "ReplaceCreature",
    "Retreat",
    "Stand",
    "FleetStep",
    "MoveFleets",
    "MoveTroops",
    "Build",
    "EndTurn",
    "IllegalAction",
    "PlaceBid",
    "RecruitFleets",
    "RecruitPhilosophers",
    "RecruitPriests",
    "RecruitTroops",
    "apply",
    "metropolis_count",
    "new_game",
    "offering_cost",
    "offerings_cost",
]
