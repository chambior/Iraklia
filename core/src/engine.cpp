#include "iraklia/engine.hpp"

#include <algorithm>
#include <array>

#include "iraklia/cycle.hpp"
#include "iraklia/queries.hpp"

namespace iraklia {

namespace {

constexpr std::size_t god_index(God god) noexcept { return static_cast<std::size_t>(god); }

template <EventSink S, class P>
void emit(S& sink, const P& payload) {
    sink.emit(Event::make(payload));
}

// --- début de cycle ------------------------------------------------------------------------

template <EventSink S>
void begin_cycle(const Board& board, State& state, const SmallVec<PlayerId, kMaxPlayers>& turn_order,
                 Rng& rng, S& sink) {
    ++state.cycle;
    refresh_creatures(state, rng);
    const GodArrangement gods =
        arrange_gods(state.cycle, state.player_count, state.gods_visible, state.gods_hidden, rng);

    std::array<std::uint16_t, kMaxPlayers> gains{};
    for (PlayerId id = 1; id <= state.player_count; ++id) {
        gains[id - 1] = income(board, state, id);
        state.player(id).gold = static_cast<std::uint16_t>(state.player(id).gold + gains[id - 1]);
    }
    state.phase = Phase::offerings;
    state.turn_order = turn_order;
    state.gods_visible = gods.visible;
    state.gods_hidden = gods.hidden;
    state.bids = {};
    state.apollo_order.clear();
    state.bid_cursor = 0;
    state.displaced = {};
    state.action_order.clear();
    state.action_cursor = 0;

    CycleStarted started;
    started.cycle = state.cycle;
    started.turn_order = state.turn_order;
    started.gods = state.gods_visible;
    started.creatures = state.creature_track;
    emit(sink, started);
    for (PlayerId id = 1; id <= state.player_count; ++id) {
        emit(sink, IncomeReceived{gains[id - 1], id, 0});
    }
}

// --- offrandes -----------------------------------------------------------------------------

template <EventSink S>
void close_offerings(State& state, S& sink) {
    // Les figurines du premier joueur à agir quittent le plateau : pas encore de figurine ici.
    IRAKLIA_ASSERT(state.figurines.empty());

    // Un joueur paie le total de ses offrandes d'un seul coup.
    std::array<SmallVec<std::uint8_t, kMaxPlayers>, kMaxPlayers + 1> amounts;
    for (std::size_t g = 1; g < kGodCount; ++g) {
        if (state.bids[g].player != 0) amounts[state.bids[g].player].push_back(state.bids[g].amount);
    }
    OfferingsPaid paid;
    for (PlayerId id = 1; id <= state.player_count; ++id) {
        if (amounts[id].empty()) continue;
        const std::uint16_t cost = offerings_cost(state.player(id), amounts[id].span());
        IRAKLIA_ASSERT(cost <= state.player(id).gold);
        state.player(id).gold = static_cast<std::uint16_t>(state.player(id).gold - cost);
        paid.payments.push_back({id, static_cast<std::uint8_t>(cost)});
    }

    state.action_order.clear();
    for (const God god : state.gods_visible) {
        const Bid& bid = state.bids[god_index(god)];
        if (bid.player != 0) state.action_order.push_back({bid.player, god});
    }
    for (const PlayerId player : state.apollo_order) {
        state.action_order.push_back({player, God::apollo});
    }
    state.phase = Phase::actions;

    emit(sink, paid);
    ActionsStarted started;
    started.order = state.action_order;
    emit(sink, started);
}

template <EventSink S>
ErrorCode place_bid(State& state, const PlaceBid& a, S& sink) {
    if (state.phase != Phase::offerings) return ErrorCode::not_offerings_phase;
    const bool apollo = a.god == God::apollo;
    if (!apollo && !state.gods_visible.contains(a.god)) return ErrorCode::god_unavailable;

    const bool resolving_displaced = state.displaced.player != 0;
    PlayerId expected = 0;
    if (resolving_displaced) {
        if (a.god == state.displaced.god) return ErrorCode::must_bid_other_god;
        expected = state.displaced.player;
    } else {
        expected = state.turn_order[state.bid_cursor];
    }
    if (a.player != expected) return ErrorCode::wrong_player;

    Bid knocked{};
    if (apollo) {
        if (a.amount != 0) return ErrorCode::apollo_is_free;
    } else {
        if (a.amount < 1) return ErrorCode::bid_too_small;
        if (a.amount > kMaxBid) return ErrorCode::bid_too_large;
        knocked = state.bids[god_index(a.god)];
        if (knocked.player != 0 && a.amount <= knocked.amount) return ErrorCode::bid_not_raised;
        // Toutes les offrandes du joueur doivent rester payables (une seule, sauf à 2 joueurs).
        SmallVec<std::uint8_t, kMaxPlayers> amounts;
        for (std::size_t g = 1; g < kGodCount; ++g) {
            if (g != god_index(a.god) && state.bids[g].player == a.player) {
                amounts.push_back(state.bids[g].amount);
            }
        }
        amounts.push_back(a.amount);
        const PlayerState& me = state.player(a.player);
        if (offerings_cost(me, amounts.span()) > me.gold) return ErrorCode::bid_unaffordable;
    }

    // L'action est légale : à partir d'ici on modifie l'état.
    emit(sink, BidPlaced{a.player, a.god, a.amount});
    if (apollo) {
        state.apollo_order.push_back(a.player);
    } else {
        state.bids[god_index(a.god)] = Bid{a.player, a.amount};
    }
    state.displaced = {};
    if (knocked.player != 0) {
        state.displaced = Displaced{knocked.player, a.god, knocked.amount};
        emit(sink, BidDisplaced{knocked.player, a.god});
    }
    if (!resolving_displaced) ++state.bid_cursor;
    if (state.displaced.player == 0 && state.bid_cursor == state.turn_order.size()) {
        close_offerings(state, sink);
    }
    return ErrorCode::ok;
}

// --- actions, Apollon, fin de cycle ----------------------------------------------------------

template <EventSink S>
void end_cycle(const Board& board, State& state, Rng& rng, S& sink) {
    const std::uint8_t target = state.player_count == 2 ? 3 : 2;  // Métropoles pour gagner
    std::array<bool, kMaxPlayers + 1> finalist{};
    std::uint16_t richest = 0;
    bool any = false;
    for (PlayerId id = 1; id <= state.player_count; ++id) {
        if (metropolis_count(board, state, id) < target) continue;
        finalist[id] = true;
        richest = std::max(richest, state.player(id).gold);
        any = true;
    }
    if (any) {  // pas de victoire en milieu de cycle : toujours à la fin du dernier tour
        GameWon won;
        for (PlayerId id = 1; id <= state.player_count; ++id) {
            if (finalist[id] && state.player(id).gold == richest) {
                won.winners.push_back(id);
                state.winners = static_cast<std::uint8_t>(state.winners | (1U << (id - 1)));
            }
        }
        state.phase = Phase::finished;
        emit(sink, won);
        return;
    }
    // Le dernier à avoir joué ouvre les offrandes du cycle suivant.
    SmallVec<PlayerId, kMaxPlayers> next_order;
    for (std::size_t i = state.action_order.size(); i-- > 0;) {
        next_order.push_back(state.action_order[i].player);
    }
    begin_cycle(board, state, next_order, rng, sink);
}

template <EventSink S>
ErrorCode end_turn(const Board& board, State& state, const EndTurn& a, Rng& rng, S& sink) {
    if (state.phase != Phase::actions) return ErrorCode::not_actions_phase;
    if (state.battle.kind != BattleKind::none) return ErrorCode::battle_in_progress;
    const ActionSlot slot = state.action_order[state.action_cursor];
    if (a.player != slot.player) return ErrorCode::wrong_player;

    std::uint8_t apollo_gold = 0;
    if (slot.god == God::apollo) {
        // Seul le premier pion d'Apollon du cycle bénit une île (et seulement s'il en possède).
        const std::uint8_t owned = owned_island_count(board, state, a.player);
        std::size_t first_entry = 0;
        while (state.action_order[first_entry].god != God::apollo) ++first_entry;
        if (first_entry == state.action_cursor && owned > 0) {
            if (a.apollo_island >= kMaxIslands || a.apollo_island == 0 ||
                state.island_owner[a.apollo_island] != a.player) {
                return ErrorCode::bad_apollo_island;
            }
        } else if (a.apollo_island != 0) {
            return ErrorCode::unexpected_apollo_island;
        }
        apollo_gold = owned == 1 ? 4 : 1;
    } else if (a.apollo_island != 0) {
        return ErrorCode::unexpected_apollo_island;
    }

    // L'action est légale : à partir d'ici on modifie l'état.
    if (slot.god == God::apollo) {
        PlayerState& me = state.player(a.player);
        me.gold = static_cast<std::uint16_t>(me.gold + apollo_gold);
        if (a.apollo_island != 0) ++state.extra_prosperity[a.apollo_island];
        emit(sink, ApolloIncome{a.player, apollo_gold, a.apollo_island});
    }
    emit(sink, TurnEnded{a.player});

    ++state.action_cursor;
    state.turn = {};
    if (state.action_cursor == state.action_order.size()) {
        end_cycle(board, state, rng, sink);
    } else {
        // Les figurines du joueur suivant quittent le plateau : pas encore de figurine ici.
        IRAKLIA_ASSERT(state.figurines.empty());
    }
    return ErrorCode::ok;
}

}  // namespace

template <EventSink S>
std::expected<State, ErrorCode> new_game(const Board& board, Rng& rng, S& sink) {
    if (board.players < 2) return std::unexpected(ErrorCode::too_few_players);

    State state;
    state.player_count = board.players;
    for (std::size_t i = 0; i < board.players; ++i) state.players[i].gold = kStartingGold;
    for (const IslandId id : board.island_ids) state.island_owner[id] = board.islands[id].owner;
    for (const auto& [player, island] : board.armies) {
        state.island_owner[island] = player;
        state.troops[island] = UnitStack(player, 1);
    }
    for (const auto& [player, cell] : board.fleets) state.fleets[cell] = UnitStack(player, 1);

    for (std::size_t i = 0; i < kCreatureCount; ++i) {
        state.creature_draw.push_back(static_cast<Creature>(i));
    }
    shuffle(rng, state.creature_draw.span());

    // À 2 joueurs, chacun a deux pions Offrande : 4 places dans l'ordre du tour, tirées au sort.
    SmallVec<PlayerId, kMaxPlayers> pawns;
    for (int round = 0; round < (board.players == 2 ? 2 : 1); ++round) {
        for (PlayerId id = 1; id <= board.players; ++id) pawns.push_back(id);
    }
    shuffle(rng, pawns.span());

    begin_cycle(board, state, pawns, rng, sink);
    return state;
}

template <EventSink S>
ErrorCode apply(const Board& board, State& state, const Action& action, Rng& rng, S& sink) {
    if (state.phase == Phase::finished) return ErrorCode::game_finished;
    switch (action.kind()) {
        case ActionKind::place_bid: return place_bid(state, action.get<PlaceBid>(), sink);
        case ActionKind::end_turn: return end_turn(board, state, action.get<EndTurn>(), rng, sink);
    }
    return ErrorCode::not_implemented;
}

template std::expected<State, ErrorCode> new_game<NullSink>(const Board&, Rng&, NullSink&);
template std::expected<State, ErrorCode> new_game<EventLog>(const Board&, Rng&, EventLog&);
template ErrorCode apply<NullSink>(const Board&, State&, const Action&, Rng&, NullSink&);
template ErrorCode apply<EventLog>(const Board&, State&, const Action&, Rng&, EventLog&);

}  // namespace iraklia
