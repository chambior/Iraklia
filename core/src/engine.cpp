#include "iraklia/engine.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <concepts>
#include <optional>
#include <span>

#include "iraklia/cycle.hpp"
#include "iraklia/last_island.hpp"
#include "iraklia/prices.hpp"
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
    refresh_creatures(state, rng, board.rules.refill_cheapest_first);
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
    for (PlayerState& p : state.players) p.temples_used = 0;  // les Temples se rechargent à chaque cycle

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

// --- figurines ---------------------------------------------------------------------------------

/// Début du tour de `player` : ses figurines d'île quittent le plateau, cartes défaussées.
void release_figurines(State& state, PlayerId player) {
    SmallVec<Figurine, 4> kept;
    for (const Figurine& figurine : state.figurines) {
        if (figurine.player == player) {
            state.creature_discard.push_back(figurine.creature);
        } else {
            kept.push_back(figurine);
        }
    }
    state.figurines = kept;
}

// --- offrandes -----------------------------------------------------------------------------

template <EventSink S>
void close_offerings(State& state, S& sink) {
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
    IRAKLIA_ASSERT(!state.action_order.empty());
    release_figurines(state, state.action_order[0].player);  // celles du premier joueur à agir

    emit(sink, paid);
    ActionsStarted started;
    started.order = state.action_order;
    emit(sink, started);
}

template <EventSink S>
ErrorCode place_bid(const Board& board, State& state, const PlaceBid& a, S& sink) {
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
        if (board.rules.bid_cap != 0 && a.amount > board.rules.bid_cap) return ErrorCode::bid_too_large;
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

// --- combats ----------------------------------------------------------------------------------

using Options = SmallVec<std::uint8_t, 15>;

/// Défenseurs restants ; à terre, le Minotaure compte pour 2 troupes à son propriétaire.
std::uint8_t defenders_left(const State& state, const Battle& battle) {
    const UnitStack stack = battle.kind == BattleKind::sea ? state.fleets[battle.where] : state.troops[battle.where];
    const std::uint8_t real = stack.owner() == battle.defender ? stack.count() : std::uint8_t{0};
    if (battle.kind == BattleKind::sea) return real;
    return static_cast<std::uint8_t>(real + minotaur_units(state, battle.where, battle.defender));
}

std::uint8_t count_of(const std::array<Building, kMaxSlots>& slots, Building kind) {
    return static_cast<std::uint8_t>(std::ranges::count(slots, kind));
}

/// +1 par Forteresse sur l'île (terre) ou par Port des îles voisines du défenseur (mer). Une
/// Métropole cumule les effets de tous les bâtiments : elle compte comme l'un et l'autre.
std::uint8_t defense_bonus(const State& state, const Board& board, const Battle& battle) {
    if (battle.kind == BattleKind::land) {
        const auto& slots = state.buildings[battle.where];
        return static_cast<std::uint8_t>(count_of(slots, Building::fortress) + count_of(slots, Building::metropolis));
    }
    unsigned bonus = 0;
    for (const IslandId island : board.island_ids) {
        if (((board.sea_islands[battle.where] >> island) & 1U) == 0 || state.island_owner[island] != battle.defender) {
            continue;
        }
        bonus += count_of(state.buildings[island], Building::port) + count_of(state.buildings[island], Building::metropolis);
    }
    return static_cast<std::uint8_t>(bonus);
}

/// Destinations de retraite de `player` : cases de mer voisines libres ou à lui (mer), îles à lui
/// reliées par une chaîne de ses flottes (terre), dans l'ordre du moteur Python.
Options valid_retreats(const Board& board, const State& state, const Battle& battle, PlayerId player) {
    Options out;
    if (battle.kind == BattleKind::sea) {
        const std::uint64_t forbidden = forbidden_seas(board, state);
        for (const Hex& n : board.sea[battle.where].neighbors()) {
            const auto cell = board.sea_index(n);
            if (!cell || ((forbidden >> *cell) & 1U) != 0) continue;  // ni le Kraken ni le rivage d'un Polyphème
            const UnitStack stack = state.fleets[*cell];
            if (stack.empty() || stack.owner() == player) out.push_back(*cell);
        }
        return out;
    }
    if (player == battle.defender &&
        (minotaur_units(state, battle.where, player) != 0 ||  // le Minotaure ne bat jamais en retraite
         figurine_on(state, Creature::medusa, battle.where) != nullptr)) {  // troupes immobilisées
        return out;
    }
    const std::uint16_t reachable = reachable_islands(board, state, player, battle.where);
    for (const IslandId island : board.island_ids) {
        if (((reachable >> island) & 1U) != 0 && state.island_owner[island] == player) out.push_back(island);
    }
    return out;
}

/// Prochain joueur qui peut battre en retraite (le défenseur d'abord), après `after` ; 0 : personne.
PlayerId next_decider(const Board& board, const State& state, const Battle& battle, PlayerId after) {
    const std::array<PlayerId, 2> order{battle.defender, battle.attacker};
    std::size_t first = 0;
    if (after != 0) first = order[0] == after ? 1 : 2;
    for (std::size_t i = first; i < order.size(); ++i) {
        if (!valid_retreats(board, state, battle, order[i]).empty()) return order[i];
    }
    return 0;
}

/// L'île `island` passe à `player` avec ses bâtiments. Son ancien propriétaire perd ses Temples (Métropoles
/// comprises) : autant de réductions déjà utilisées ce cycle lui sont rendues, sans descendre sous 0, pour
/// qu'il garde celles de ses autres Temples ; le nouveau propriétaire les gagne (recharge).
void take_island(State& state, IslandId island, PlayerId player) {
    if (const PlayerId before = state.island_owner[island]; before != 0 && before != player) {
        const auto temples = std::ranges::count_if(state.buildings[island], [](Building b) {
            return b == Building::temple || b == Building::metropolis;
        });
        std::uint8_t& used = state.player(before).temples_used;
        used = static_cast<std::uint8_t>(used > temples ? used - temples : 0);
    }
    state.island_owner[island] = player;
}

/// `player` prend la case ou l'île du combat avec `units` unités.
void occupy(State& state, const Battle& battle, PlayerId player, std::uint8_t units) {
    if (battle.kind == BattleKind::sea) {
        state.fleets[battle.where] = UnitStack(player, units);
    } else {
        state.troops[battle.where] = UnitStack(player, units);
        take_island(state, battle.where, player);  // les bâtiments suivent l'île
    }
    state.battle = {};
}

template <EventSink S>
void conclude(State& state, const Battle& battle, S& sink) {
    PlayerId winner = 0;
    if (battle.attackers == 0) {
        // À terre, si tout le monde est anéanti, le défenseur garde l'île (sans troupes).
        winner = defenders_left(state, battle) != 0 ? battle.defender : PlayerId{0};
        state.battle = {};
    } else {
        winner = battle.attacker;
        occupy(state, battle, battle.attacker, battle.attackers);
    }
    emit(sink, BattleEnded{battle.kind, battle.where, winner, EndedBy::elimination});
}

template <EventSink S>
void offer_retreat(const Board& board, State& state, PlayerId decider, S& sink) {
    state.battle.deciding = decider;
    emit(sink, RetreatOffered{state.battle.kind, decider, valid_retreats(board, state, state.battle, decider)});
}

/// La figurine quitte le plateau et sa carte est défaussée.
void remove_figurine(State& state, Creature creature, IslandId island) {
    SmallVec<Figurine, 4> kept;
    for (const Figurine& figurine : state.figurines) {
        if (figurine.creature == creature && figurine.island == island) {
            state.creature_discard.push_back(figurine.creature);
        } else {
            kept.push_back(figurine);
        }
    }
    state.figurines = kept;
}

/// Joue des assauts jusqu'à la fin du combat ou jusqu'à une décision de retraite.
template <EventSink S>
void run_assaults(const Board& board, State& state, Rng& rng, S& sink) {
    while (state.battle.kind != BattleKind::none && state.battle.deciding == 0) {
        Battle battle = state.battle;
        const std::uint8_t bonus = defense_bonus(state, board, battle);
        const std::uint8_t attacker_roll = rng.die();  // l'attaquant lance d'abord
        const std::uint8_t defender_roll = rng.die();
        const std::uint8_t attackers_before = battle.attackers;
        const std::uint8_t defenders_before = defenders_left(state, battle);
        const unsigned attacker_total = attacker_roll + attackers_before;
        const unsigned defender_total = defender_roll + defenders_before + bonus;
        const bool attacker_loses = attacker_total <= defender_total;
        const bool defender_loses = defender_total <= attacker_total;

        if (defender_loses) {
            UnitStack& stack = battle.kind == BattleKind::sea ? state.fleets[battle.where] : state.troops[battle.where];
            if (stack.owner() == battle.defender && !stack.empty()) {
                stack = stack.count() == 1 ? UnitStack{} : UnitStack(stack.owner(), static_cast<std::uint8_t>(stack.count() - 1));
            } else {
                remove_figurine(state, Creature::minotaur, battle.where);  // seul le Minotaure reste : il est éliminé
            }
        }
        if (attacker_loses) --battle.attackers;
        const std::uint8_t left = defenders_left(state, battle);
        emit(sink, AssaultResolved{battle.kind, battle.where, attacker_roll, defender_roll, bonus, battle.attackers, left,
                                   battle.attacker, battle.defender, attackers_before, defenders_before});
        state.battle = battle;
        if (battle.attackers == 0 || left == 0) {
            conclude(state, battle, sink);
            return;
        }
        if (const PlayerId decider = next_decider(board, state, battle, 0); decider != 0) {
            offer_retreat(board, state, decider, sink);
        }
    }
}

/// Un déplacement qui entre chez un adversaire ouvre un combat : le premier assaut se joue aussitôt.
template <EventSink S>
void open_battle(const Board& board, State& state, const Battle& battle, Rng& rng, S& sink) {
    state.battle = battle;
    emit(sink, BattleStarted{battle.kind, battle.where, battle.attacker, battle.attackers, battle.defender});
    run_assaults(board, state, rng, sink);
}

// --- recruter et construire ------------------------------------------------------------------

using prices::kFleet;
using prices::kPhilosopher;
using prices::kPriest;
using prices::kTroop;
constexpr unsigned kMaxFleets = 8;
constexpr unsigned kMaxTroops = 8;
constexpr std::uint8_t kBuildCost = prices::kBuild;
constexpr std::array<Building, 4> kBasicBuildings{Building::port, Building::fortress,
                                                  Building::temple, Building::university};

/// Le joueur dont c'est le tour d'actions, et son dieu (ou l'erreur : phase, combat, joueur).
struct Acting {
    ErrorCode error = ErrorCode::ok;
    God god = God::apollo;
};

Acting acting_god(const State& state, PlayerId player) {
    if (state.phase != Phase::actions) return {ErrorCode::not_actions_phase};
    if (state.battle.kind != BattleKind::none) return {ErrorCode::battle_in_progress};
    const ActionSlot slot = state.action_order[state.action_cursor];
    if (player != slot.player) return {ErrorCode::wrong_player};
    return {ErrorCode::ok, slot.god};
}

/// Prix de `count` unités quand `already` ont déjà été recrutées ce tour ; `cost < 0` si refusé.
template <std::size_t N>
std::optional<std::uint8_t> unit_price(const std::array<std::uint8_t, N>& table, unsigned already,
                                       unsigned count) {
    const auto total = prices::recruit_cost(table, static_cast<int>(already), static_cast<int>(count));
    if (!total) return std::nullopt;
    return static_cast<std::uint8_t>(*total);
}

unsigned units_in_play(std::span<const UnitStack> stacks, PlayerId player) {
    unsigned total = 0;
    for (const UnitStack& stack : stacks) {
        if (stack.owner() == player) total += stack.count();
    }
    return total;
}

bool owns_island(const State& state, PlayerId player, IslandId island) {
    return island > 0 && island < kMaxIslands && state.island_owner[island] == player;
}

void spend(State& state, PlayerId player, std::uint8_t cost) {
    state.player(player).gold = static_cast<std::uint16_t>(state.player(player).gold - cost);
}

template <EventSink S>
ErrorCode recruit_fleets(const Board& board, State& state, const RecruitFleets& a, Rng& rng, S& sink) {
    const Acting who = acting_god(state, a.player);
    if (who.error != ErrorCode::ok) return who.error;
    if (who.god != God::poseidon) return ErrorCode::wrong_god;
    const auto cost = unit_price(kFleet, state.turn.recruited, static_cast<unsigned>(a.seas.size()));
    if (!cost) return ErrorCode::bad_unit_count;
    if (units_in_play(state.fleets, a.player) + a.seas.size() > kMaxFleets) return ErrorCode::fleet_limit;

    PlayerId attacked = 0;  // propriétaire de la mer attaquée, 0 : aucune
    const std::uint64_t forbidden = forbidden_seas(board, state);
    for (const SeaIndex sea : a.seas) {
        if (sea >= board.sea.size()) return ErrorCode::not_a_sea;
        if (((forbidden >> sea) & 1U) != 0) return ErrorCode::forbidden_sea;
        bool near_own_island = false;
        for (const Hex& neighbour : board.sea[sea].neighbors()) {
            if (owns_island(state, a.player, board.island_at(neighbour))) near_own_island = true;
        }
        if (!near_own_island) return ErrorCode::not_near_own_island;
        const UnitStack stack = state.fleets[sea];
        if (!stack.empty() && stack.owner() != a.player) {
            for (const SeaIndex other : a.seas) {
                if (other != a.seas[0]) return ErrorCode::several_attacked_seas;
            }
            attacked = stack.owner();
        }
    }
    if (*cost > state.player(a.player).gold) return ErrorCode::not_enough_gold;

    if (attacked != 0) {
        // Recruter sur une mer occupée par un adversaire : toutes les flottes arrivent ensemble
        // sur cette case et l'attaquent.
        spend(state, a.player, *cost);
        state.turn.recruited = static_cast<std::uint8_t>(state.turn.recruited + a.seas.size());
        const auto count = static_cast<std::uint8_t>(a.seas.size());
        emit(sink, Recruited{a.player, Unit::fleet, count, *cost});
        open_battle(board, state, Battle{BattleKind::sea, a.seas[0], a.player, count, attacked, 0}, rng, sink);
        return ErrorCode::ok;
    }

    for (const SeaIndex sea : a.seas) {
        const std::uint8_t count = state.fleets[sea].count();
        state.fleets[sea] = UnitStack(a.player, static_cast<std::uint8_t>(count + 1));
    }
    spend(state, a.player, *cost);
    state.turn.recruited = static_cast<std::uint8_t>(state.turn.recruited + a.seas.size());
    emit(sink, Recruited{a.player, Unit::fleet, static_cast<std::uint8_t>(a.seas.size()), *cost});
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode recruit_troops(State& state, const RecruitTroops& a, S& sink) {
    const Acting who = acting_god(state, a.player);
    if (who.error != ErrorCode::ok) return who.error;
    if (who.god != God::ares) return ErrorCode::wrong_god;
    const auto cost = unit_price(kTroop, state.turn.recruited, static_cast<unsigned>(a.islands.size()));
    if (!cost) return ErrorCode::bad_unit_count;
    if (units_in_play(state.troops, a.player) + a.islands.size() > kMaxTroops) return ErrorCode::troop_limit;
    for (const IslandId island : a.islands) {
        if (!owns_island(state, a.player, island)) return ErrorCode::not_your_island;
        const UnitStack stack = state.troops[island];
        if (!stack.empty() && stack.owner() != a.player) return ErrorCode::foreign_troops;
    }
    if (*cost > state.player(a.player).gold) return ErrorCode::not_enough_gold;

    for (const IslandId island : a.islands) {
        const std::uint8_t count = state.troops[island].count();
        state.troops[island] = UnitStack(a.player, static_cast<std::uint8_t>(count + 1));
    }
    spend(state, a.player, *cost);
    state.turn.recruited = static_cast<std::uint8_t>(state.turn.recruited + a.islands.size());
    emit(sink, Recruited{a.player, Unit::troop, static_cast<std::uint8_t>(a.islands.size()), *cost});
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode recruit_priests(const Board& board, State& state, const RecruitPriests& a, S& sink) {
    const Acting who = acting_god(state, a.player);
    if (who.error != ErrorCode::ok) return who.error;
    if (who.god != God::zeus) return ErrorCode::wrong_god;
    const auto cost = unit_price(kPriest, state.turn.recruited, a.count);
    if (!cost) return ErrorCode::bad_unit_count;
    unsigned taken = 0;
    for (PlayerId id = 1; id <= state.player_count; ++id) taken += state.player(id).priests;
    if (const unsigned pool = board.rules.priests; pool != 0 && taken + a.count > pool) {
        return ErrorCode::priest_pool_empty;
    }
    if (*cost > state.player(a.player).gold) return ErrorCode::not_enough_gold;

    spend(state, a.player, *cost);
    state.player(a.player).priests = static_cast<std::uint8_t>(state.player(a.player).priests + a.count);
    state.turn.recruited = static_cast<std::uint8_t>(state.turn.recruited + a.count);
    emit(sink, Recruited{a.player, Unit::priest, a.count, *cost});
    return ErrorCode::ok;
}

using Buildings = std::array<std::array<Building, kMaxSlots>, kMaxIslands>;

bool has_metropolis(const std::array<Building, kMaxSlots>& slots) {
    return std::ranges::find(slots, Building::metropolis) != slots.end();
}

/// Le propriétaire de `island` perd `count` Temples (Métropoles comprises) : autant de réductions déjà
/// utilisées ce cycle lui sont rendues, sans descendre sous 0 (docs/rules.md §5, Temple).
void lose_temples(State& state, IslandId island, unsigned count) {
    const PlayerId owner = state.island_owner[island];
    if (owner == 0 || count == 0) return;
    std::uint8_t& used = state.player(owner).temples_used;
    used = static_cast<std::uint8_t>(used > count ? used - count : 0);
}

/// Remplace les bâtiments par `after`. Chaque Temple ou Métropole retiré compte comme un Temple perdu
/// (Géant, Cyclope, Métropole posée par-dessus), sauf le Temple d'une conversion des 4 types en Métropole
/// (`converted` : la Métropole le remplace, sans recharge).
void commit_buildings(const Board& board, State& state, const Buildings& after, bool converted, IslandId converted_from = 0) {
    for (const IslandId island : board.island_ids) {
        unsigned lost = 0;
        for (std::size_t slot = 0; slot < kMaxSlots; ++slot) {
            const Building was = state.buildings[island][slot];
            if ((was == Building::temple || was == Building::metropolis) && after[island][slot] != was) ++lost;
        }
        if (converted && island == converted_from && lost > 0) --lost;
        lose_temples(state, island, lost);
    }
    state.buildings = after;
}

bool slot_is_free(const Board& board, const Buildings& buildings, IslandId island, unsigned slot) {
    if (slot >= board.islands[island].size) return false;
    if (buildings[island][slot] != Building::none) return false;
    // l'emplacement 1 est pris par la Métropole qui occupe aussi l'emplacement 0
    return !(slot == 1 && buildings[island][0] == Building::metropolis);
}

/// Pose une Métropole sur `island` dans `buildings` (copie de travail). Elle écrase les
/// emplacements 0 et 1. Si l'île en a déjà une : il faut une autre île du joueur sans Métropole ;
/// s'il n'y en a pas, la nouvelle « écrase » l'ancienne et rien ne change.
ErrorCode place_metropolis(const Board& board, const State& state, PlayerId player, IslandId island,
                           Buildings& buildings) {
    if (!owns_island(state, player, island)) return ErrorCode::not_your_island;
    if (has_metropolis(buildings[island])) {
        for (const IslandId other : board.island_ids) {
            if (state.island_owner[other] == player && !has_metropolis(buildings[other])) {
                return ErrorCode::metropolis_island_taken;
            }
        }
        return ErrorCode::ok;
    }
    buildings[island][0] = Building::metropolis;
    if (board.islands[island].size >= 2) buildings[island][1] = Building::none;
    return ErrorCode::ok;
}

/// Vrai si les îles de `player` portent, dans `buildings`, les 4 types de bâtiments.
bool has_all_types(const Board& board, const State& state, PlayerId player, const Buildings& buildings) {
    std::array<bool, 4> found{};
    for (const IslandId island : board.island_ids) {
        if (state.island_owner[island] != player) continue;
        for (std::size_t kind = 0; kind < 4; ++kind) {
            if (std::ranges::find(buildings[island], kBasicBuildings[kind]) != buildings[island].end()) {
                found[kind] = true;
            }
        }
    }
    return std::ranges::all_of(found, [](bool f) { return f; });
}

/// Si les 4 types sont réunis, les remplace par une Métropole sur `metropolis_island`.
/// `buildings` est la disposition déjà modifiée ; elle n'est touchée qu'en cas de succès.
ErrorCode finish_buildings(const Board& board, const State& state, PlayerId player, Buildings& buildings,
                           IslandId metropolis_island, const SmallVec<SlotRef, 4>& remove, bool& created,
                           IslandId* temple_island = nullptr) {
    created = false;
    if (!has_all_types(board, state, player, buildings)) {
        return remove.empty() ? ErrorCode::ok : ErrorCode::nothing_to_remove;
    }
    if (metropolis_island == 0) return ErrorCode::metropolis_island_needed;

    // un bâtiment de chaque type à retirer
    std::array<SlotRef, 4> doomed{};
    if (!remove.empty()) {
        if (remove.size() != 4) return ErrorCode::bad_removal;
        std::array<bool, 4> seen{};
        for (std::size_t i = 0; i < 4; ++i) {
            const SlotRef ref = remove[i];
            if (!owns_island(state, player, ref.island) || ref.slot >= board.islands[ref.island].size) {
                return ErrorCode::bad_removal;
            }
            const auto kind = std::ranges::find(kBasicBuildings, buildings[ref.island][ref.slot]);
            if (kind == kBasicBuildings.end()) return ErrorCode::bad_removal;
            seen[static_cast<std::size_t>(kind - kBasicBuildings.begin())] = true;
            doomed[i] = ref;
        }
        if (!std::ranges::all_of(seen, [](bool f) { return f; })) return ErrorCode::bad_removal;
    } else {
        for (std::size_t kind = 0; kind < 4; ++kind) {
            std::size_t sites = 0;
            for (const IslandId island : board.island_ids) {
                if (state.island_owner[island] != player) continue;
                for (std::uint8_t slot = 0; slot < board.islands[island].size; ++slot) {
                    if (buildings[island][slot] != kBasicBuildings[kind]) continue;
                    if (++sites == 1) doomed[kind] = SlotRef{island, slot};
                }
            }
            if (sites != 1) return ErrorCode::ambiguous_removal;
        }
    }
    for (const SlotRef ref : doomed) {
        if (temple_island != nullptr && buildings[ref.island][ref.slot] == Building::temple) *temple_island = ref.island;
        buildings[ref.island][ref.slot] = Building::none;
    }
    if (const ErrorCode error = place_metropolis(board, state, player, metropolis_island, buildings);
        error != ErrorCode::ok) {
        return error;
    }
    created = true;
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode recruit_philosophers(const Board& board, State& state, const RecruitPhilosophers& a, S& sink) {
    const Acting who = acting_god(state, a.player);
    if (who.error != ErrorCode::ok) return who.error;
    if (who.god != God::athena) return ErrorCode::wrong_god;
    const auto cost = unit_price(kPhilosopher, state.turn.recruited, a.count);
    if (!cost) return ErrorCode::bad_unit_count;
    unsigned held = 0;  // cartes chez les joueurs ; les autres (défaussées ou jamais prises) sont à la pioche
    for (PlayerId id = 1; id <= state.player_count; ++id) held += state.player(id).philosophers;
    if (const unsigned pool = board.rules.philosophers; pool != 0 && held + a.count > pool) {
        return ErrorCode::philosopher_pool_empty;
    }
    const unsigned total = state.player(a.player).philosophers + a.count;
    if (a.metropolis_islands.size() != total / 4) return ErrorCode::wrong_metropolis_count;  // chaque 4e : Métropole

    Buildings buildings = state.buildings;
    for (const IslandId island : a.metropolis_islands) {
        if (const ErrorCode error = place_metropolis(board, state, a.player, island, buildings);
            error != ErrorCode::ok) {
            return error;
        }
    }
    if (*cost > state.player(a.player).gold) return ErrorCode::not_enough_gold;

    spend(state, a.player, *cost);
    state.player(a.player).philosophers = static_cast<std::uint8_t>(total % 4);
    commit_buildings(board, state, buildings, false);
    state.turn.recruited = static_cast<std::uint8_t>(state.turn.recruited + a.count);
    emit(sink, Recruited{a.player, Unit::philosopher, a.count, *cost});
    for (const IslandId island : a.metropolis_islands) emit(sink, MetropolisCreated{a.player, island});
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode build(const Board& board, State& state, const Build& a, S& sink) {
    const Acting who = acting_god(state, a.player);
    if (who.error != ErrorCode::ok) return who.error;
    Building building = Building::none;
    switch (who.god) {
        case God::poseidon: building = Building::port; break;
        case God::ares: building = Building::fortress; break;
        case God::zeus: building = Building::temple; break;
        case God::athena: building = Building::university; break;
        case God::apollo: return ErrorCode::wrong_god;
    }
    if (!owns_island(state, a.player, a.island)) return ErrorCode::not_your_island;
    if (!slot_is_free(board, state.buildings, a.island, a.slot)) return ErrorCode::slot_not_free;

    Buildings buildings = state.buildings;
    buildings[a.island][a.slot] = building;
    bool created = false;
    IslandId temple_island = 0;
    if (const ErrorCode error =
            finish_buildings(board, state, a.player, buildings, a.metropolis_island, a.remove, created, &temple_island);
        error != ErrorCode::ok) {
        return error;
    }
    if (kBuildCost > state.player(a.player).gold) return ErrorCode::not_enough_gold;

    spend(state, a.player, kBuildCost);
    commit_buildings(board, state, buildings, created, temple_island);
    emit(sink, Built{a.player, a.island, a.slot, building, kBuildCost});
    if (created) emit(sink, MetropolisCreated{a.player, a.metropolis_island});
    return ErrorCode::ok;
}

// --- déplacer --------------------------------------------------------------------------------

constexpr std::uint8_t kMoveCost = 1;

void remove_fleets(std::array<UnitStack, kMaxSea>& fleets, SeaIndex cell, std::uint8_t count) {
    const UnitStack here = fleets[cell];
    fleets[cell] = here.count() == count ? UnitStack{}
                                         : UnitStack(here.owner(), static_cast<std::uint8_t>(here.count() - count));
}

void add_fleets(std::array<UnitStack, kMaxSea>& fleets, SeaIndex cell, PlayerId player, std::uint8_t count) {
    fleets[cell] = UnitStack(player, static_cast<std::uint8_t>(fleets[cell].count() + count));
}

/// Résultat d'un déplacement de groupe, calculé sur une copie : l'état n'est touché que si tout est valide.
struct GroupMove {
    std::array<UnitStack, kMaxSea> fleets{};
    decltype(FleetsMoved::path) path{};
    Battle battle{};  // combat ouvert par l'arrivée du groupe, s'il y en a un
};

/// Déplace `count` flottes de `origin` le long de `steps` (au plus 3 cases pour Poséidon : la limite est
/// vérifiée par l'appelant), en ramassant et en laissant des flottes en route.
ErrorCode group_move(const Board& board, const State& state, PlayerId player, SeaIndex origin, std::uint8_t count,
                     std::span<const FleetStep> steps, GroupMove& out) {
    if (steps.empty()) return ErrorCode::bad_step_count;
    if (origin >= board.sea.size() || state.fleets[origin].owner() != player || state.fleets[origin].empty()) {
        return ErrorCode::no_fleet_here;
    }
    if (count < 1 || count > state.fleets[origin].count()) return ErrorCode::not_enough_units;

    const std::uint64_t forbidden = forbidden_seas(board, state);
    out.fleets = state.fleets;  // copie de travail : l'état n'est modifié qu'une fois tout validé
    remove_fleets(out.fleets, origin, count);
    std::uint8_t group = count;
    SeaIndex position = origin;
    for (std::size_t index = 0; index < steps.size(); ++index) {
        const FleetStep step = steps[index];
        if (group == 0) return ErrorCode::group_empty;
        if (step.to >= board.sea.size()) return ErrorCode::not_a_sea;
        if (((board.sea_near[position] >> step.to) & 1U) == 0) return ErrorCode::not_adjacent;
        if (step.to == state.kraken) return ErrorCode::forbidden_sea;
        if (board.rules.polyphemus_blocks_passage && ((forbidden >> step.to) & 1U) != 0) {
            return ErrorCode::forbidden_sea;  // pas même en passant
        }
        out.path.push_back(step.to);
        position = step.to;
        const UnitStack occupant = out.fleets[position];
        if (!occupant.empty() && occupant.owner() != player) {
            if (index + 1 != steps.size()) return ErrorCode::enemy_in_the_way;
            if (step.pickup != 0 || step.drop != 0) return ErrorCode::bad_drop;
            out.battle = Battle{BattleKind::sea, position, player, group, occupant.owner(), 0};
            group = 0;
            break;
        }
        if (step.pickup != 0) {
            if (!board.rules.fleet_pickup) return ErrorCode::pickup_disabled;
            if (occupant.empty() || occupant.count() < step.pickup) return ErrorCode::nothing_to_pick_up;
            remove_fleets(out.fleets, position, step.pickup);
            group = static_cast<std::uint8_t>(group + step.pickup);
        }
        if (step.drop > group) return ErrorCode::bad_drop;
        if (step.drop != 0) {
            if (((forbidden >> position) & 1U) != 0) return ErrorCode::forbidden_sea;  // on ne s'arrête pas ici
            add_fleets(out.fleets, position, player, step.drop);
            group = static_cast<std::uint8_t>(group - step.drop);
        }
    }
    if (group != 0) {
        if (((forbidden >> position) & 1U) != 0) return ErrorCode::forbidden_sea;
        add_fleets(out.fleets, position, player, group);
    }
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode move_fleets(const Board& board, State& state, const MoveFleets& a, Rng& rng, S& sink) {
    const Acting who = acting_god(state, a.player);
    if (who.error != ErrorCode::ok) return who.error;
    if (who.god != God::poseidon) return ErrorCode::wrong_god;
    GroupMove move;
    if (const ErrorCode error = group_move(board, state, a.player, a.origin, a.count, a.steps.span(), move);
        error != ErrorCode::ok) {
        return error;
    }
    if (kMoveCost > state.player(a.player).gold) return ErrorCode::not_enough_gold;
    state.fleets = move.fleets;
    spend(state, a.player, kMoveCost);
    emit(sink, FleetsMoved{a.player, a.origin, move.path});
    if (move.battle.kind != BattleKind::none) open_battle(board, state, move.battle, rng, sink);
    return ErrorCode::ok;
}

/// Départ, nombre et île d'arrivée d'un débarquement de troupes (validations communes à Arès et au
/// Pégase ; la chaîne de flottes n'est vérifiée que pour Arès).
ErrorCode check_landing(const Board& board, const State& state, PlayerId player, IslandId origin, IslandId destination,
                        std::uint8_t count) {
    if (origin == destination) return ErrorCode::same_island;
    if (origin >= kMaxIslands || state.troops[origin].empty() || state.troops[origin].owner() != player) {
        return ErrorCode::no_troops_here;
    }
    if (count < 1 || count > state.troops[origin].count()) return ErrorCode::not_enough_units;
    if (destination == 0 || destination >= kMaxIslands || board.islands[destination].id != destination) {
        return ErrorCode::unknown_island;
    }
    if (figurine_on(state, Creature::medusa, origin) != nullptr) return ErrorCode::medusa_blocks;
    return ErrorCode::ok;
}

/// Comment les troupes arrivent, pour bâtir l'état après conquête (docs/derniere-ile.md §2).
struct Landing {
    IslandId origin = 0;
    std::uint8_t count = 0;
    bool pegasus = false;  // par Pégase (ou la Chimère en Pégase) : la carte part à la défausse
    bool certificate = true;  // faux : seulement le compte de Métropoles (§4), pour `effect_possible`
    std::uint8_t cost = 0;    // PO encore à payer pour ce débarquement (déplacement d'Arès)
};

/// On n'attaque pas la dernière île d'un joueur, sauf si l'attaquant a le compte de la victoire juste
/// après la conquête et que la partie se termine forcément à la fin du cycle (règles 1.0.4 :
/// docs/derniere-ile.md ; avant : Métropoles de l'attaquant et de l'île visée seulement). La preuve se
/// fait avant le combat, dans l'état où l'île serait prise : elle ne dépend pas des dés.
ErrorCode check_last_island(const Board& board, const State& state, PlayerId player, IslandId destination,
                            const Landing& landing = {}) {
    const PlayerId owner = state.island_owner[destination];
    if (owner == 0 || owner == player || owned_island_count(board, state, owner) > 1) return ErrorCode::ok;
    const unsigned target = state.player_count == 2 ? 3 : 2;
    if (!board.rules.last_island_proof) {
        const unsigned gain = has_metropolis(state.buildings[destination]) ? 1 : 0;
        return metropolis_count(board, state, player) + gain < target ? ErrorCode::last_island : ErrorCode::ok;
    }
    // l'état après conquête : l'île et ses bâtiments à l'attaquant, ses troupes dessus, la carte jouée
    State after = state;
    after.island_owner[destination] = player;
    after.battle = {};
    if (landing.count != 0 && landing.origin < kMaxIslands) {
        const UnitStack here = after.troops[landing.origin];
        after.troops[landing.origin] =
            here.count() <= landing.count ? UnitStack{} : UnitStack(player, static_cast<std::uint8_t>(here.count() - landing.count));
        after.troops[destination] = UnitStack(player, landing.count);
    }
    // Pégase va à la défausse ; avec la Chimère, la défausse est remélangée : la garder pleine est prudent.
    // `effect_possible` vérifie avant l'achat : la carte quitte alors la piste (sinon elle serait aux deux endroits).
    if (landing.pegasus) {
        for (Creature& card : after.creature_track) {
            if (card == Creature::pegasus) card = Creature::none;
        }
        if (!after.creature_discard.contains(Creature::pegasus)) after.creature_discard.push_back(Creature::pegasus);
    }
    PlayerState& me = after.player(player);
    me.gold = static_cast<std::uint16_t>(me.gold > landing.cost ? me.gold - landing.cost : 0);
    if (metropolises_after_conquest(board, after, player) < target) return ErrorCode::last_island;
    if (!landing.certificate) return ErrorCode::ok;
    // permise telle quelle, ou avec l'obligation de vider la piste (armée à la conquête, `apply`)
    return last_island_verdict(board, after, player).allowed ? ErrorCode::ok : ErrorCode::last_island;
}

/// Débarque les troupes (validées) : prise d'une île vide, ou ouverture d'un combat. Le premier
/// assaut n'est pas joué ici : l'appelant le lance (`run_assaults`) quand `state.battle` est ouvert.
template <EventSink S>
void land_troops(State& state, PlayerId player, IslandId origin, IslandId destination, std::uint8_t count, S& sink) {
    const UnitStack here = state.troops[origin];
    const PlayerId owner = state.island_owner[destination];
    const UnitStack defenders = state.troops[destination];
    // le Minotaure seul défend l'île de son propriétaire
    const bool minotaur_alone = defenders.empty() && owner != 0 && owner != player && minotaur_units(state, destination, owner) != 0;
    state.troops[origin] =
        here.count() == count ? UnitStack{} : UnitStack(player, static_cast<std::uint8_t>(here.count() - count));
    emit(sink, TroopsMoved{player, origin, destination, count});
    if (minotaur_alone || (!defenders.empty() && defenders.owner() != player)) {  // l'île reste à son défenseur jusqu'à la fin du combat
        const PlayerId defender = minotaur_alone ? owner : defenders.owner();
        state.battle = Battle{BattleKind::land, destination, player, count, defender, 0};
        emit(sink, BattleStarted{BattleKind::land, destination, player, count, defender});
        return;
    }
    state.troops[destination] = UnitStack(player, static_cast<std::uint8_t>(defenders.count() + count));
    if (owner != player) {  // île vide : prise sans combat, même avec une Forteresse
        take_island(state, destination, player);
        emit(sink, IslandCaptured{player, destination});
    }
}

template <EventSink S>
ErrorCode move_troops(const Board& board, State& state, const MoveTroops& a, Rng& rng, S& sink) {
    const Acting who = acting_god(state, a.player);
    if (who.error != ErrorCode::ok) return who.error;
    if (who.god != God::ares) return ErrorCode::wrong_god;
    if (const ErrorCode error = check_landing(board, state, a.player, a.origin, a.destination, a.count);
        error != ErrorCode::ok) {
        return error;
    }
    if (((reachable_islands(board, state, a.player, a.origin) >> a.destination) & 1U) == 0) {
        return ErrorCode::no_fleet_chain;
    }
    if (const ErrorCode error = check_last_island(board, state, a.player, a.destination,
                                                       Landing{a.origin, a.count, false, true, kMoveCost});
        error != ErrorCode::ok) {
        return error;
    }
    if (kMoveCost > state.player(a.player).gold) return ErrorCode::not_enough_gold;

    spend(state, a.player, kMoveCost);
    land_troops(state, a.player, a.origin, a.destination, a.count, sink);
    if (state.battle.kind != BattleKind::none) run_assaults(board, state, rng, sink);
    return ErrorCode::ok;
}

// --- créatures ---------------------------------------------------------------------------------

constexpr std::uint8_t kReplaceCost = 1;  // Zeus : remplacer une créature visible

/// Créature dont les paramètres sont ceux de cet effet (`none` : paramètres incohérents).
template <class E>
constexpr Creature effect_creature(const E& effect) noexcept {
    switch (effect.kind()) {
        case EffectKind::fates: return Creature::fates;
        case EffectKind::siren: return Creature::siren;
        case EffectKind::pegasus: return Creature::pegasus;
        case EffectKind::giant: return Creature::giant;
        case EffectKind::cyclops: return Creature::cyclops;
        case EffectKind::sphinx: return Creature::sphinx;
        case EffectKind::harpy: return Creature::harpy;
        case EffectKind::griffin: return Creature::griffin;
        case EffectKind::satyr: return Creature::satyr;
        case EffectKind::dryad: return Creature::dryad;
        case EffectKind::sylph: return Creature::sylph;
        case EffectKind::chimera: return Creature::chimera;
        case EffectKind::polyphemus: return Creature::polyphemus;
        case EffectKind::kraken: return Creature::kraken;
        case EffectKind::nothing: return Creature::none;  // vaut pour toute carte : voir `no_effect_allowed`
        case EffectKind::figurine: {  // Minotaure, Méduse ou Chiron : la carte nommée par l'effet
            const Creature named = effect.template get<FigurineEffect>().creature;
            return named == Creature::minotaur || named == Creature::medusa || named == Creature::chiron
                       ? named
                       : Creature::none;
        }
    }
    return Creature::none;
}

constexpr std::uint16_t kSphinxPrice = 2;

bool valid_target(const State& state, PlayerId player, PlayerId target) {
    return target >= 1 && target <= state.player_count && target != player;
}

void take_one(UnitStack& stack) {
    stack = stack.count() == 1 ? UnitStack{} : UnitStack(stack.owner(), static_cast<std::uint8_t>(stack.count() - 1));
}

/// Les créatures ne touchent pas une île protégée par Chiron.
ErrorCode check_protected(const State& state, IslandId island) {
    return figurine_on(state, Creature::chiron, island) != nullptr ? ErrorCode::protected_island : ErrorCode::ok;
}

/// Vrai si l'effet de `creature` est possible pour `player` (docs/derniere-ile.md §6.3) : il est alors
/// obligatoire. Le Sphinx et le Zéphyr sont facultatifs, ils ne sont pas traités ici.
bool effect_possible(const Board& board, const State& state, PlayerId player, Creature creature) {
    const auto opponent_has = [&](auto count) {
        for (PlayerId other = 1; other <= state.player_count; ++other) {
            if (other != player && count(state.player(other)) > 0) return true;
        }
        return false;
    };
    switch (creature) {
        case Creature::dryad: return opponent_has([](const PlayerState& p) { return p.priests; });
        case Creature::satyr: {
            if (!opponent_has([](const PlayerState& p) { return p.philosophers; })) return false;
            // le 4e Philosophe devient une Métropole : il faut une île pour la poser
            return state.player(player).philosophers + 1U != 4 || owned_island_count(board, state, player) > 0;
        }
        case Creature::harpy:
            return std::ranges::any_of(board.island_ids, [&](IslandId island) {
                return !state.troops[island].empty() && check_protected(state, island) == ErrorCode::ok;
            });
        case Creature::giant:
            return std::ranges::any_of(board.island_ids, [&](IslandId island) {
                if (check_protected(state, island) != ErrorCode::ok) return false;
                return std::ranges::any_of(state.buildings[island], [](Building b) {
                    return b != Building::none && b != Building::metropolis;
                });
            });
        case Creature::siren:
            for (SeaIndex cell = 0; cell < board.sea.size(); ++cell) {
                const UnitStack stack = state.fleets[cell];
                if (!stack.empty() && stack.owner() != player && stack.count() == 1) return true;
            }
            return false;
        case Creature::cyclops:
            return std::ranges::any_of(board.island_ids, [&](IslandId island) {
                return state.island_owner[island] == player &&
                       std::ranges::any_of(state.buildings[island], [](Building b) {
                           return std::ranges::find(kBasicBuildings, b) != kBasicBuildings.end();
                       });
            });
        case Creature::pegasus:
            for (const IslandId origin : board.island_ids) {
                const UnitStack army = state.troops[origin];
                if (army.empty() || army.owner() != player) continue;
                if (figurine_on(state, Creature::medusa, origin) != nullptr) continue;
                for (const IslandId destination : board.island_ids) {
                    if (destination == origin || check_protected(state, destination) != ErrorCode::ok) continue;
                    // la même vérification que le déplacement lui-même : sinon un Pégase dont tous les
                    // déplacements sont refusés ne pourrait jamais être acheté
                    if (check_last_island(board, state, player, destination, Landing{origin, 1, true}) == ErrorCode::ok) {
                        return true;
                    }
                }
            }
            return false;
        case Creature::chimera: return !state.creature_discard.empty();
        case Creature::sphinx:
        case Creature::sylph: return false;  // facultatifs
        case Creature::fates:
        case Creature::griffin:
        case Creature::minotaur:
        case Creature::medusa:
        case Creature::chiron:
        case Creature::polyphemus:
        case Creature::kraken: return true;  // toujours applicables
        case Creature::none: return false;
    }
    return true;
}

/// Achat sans effet (`NoEffect`) de `creature` : seulement avec les règles 1.0.4, et si son effet est impossible.
ErrorCode no_effect_allowed(const Board& board, const State& state, PlayerId player, Creature creature) {
    if (!board.rules.mandatory_effects) return ErrorCode::effect_mismatch;
    return effect_possible(board, state, player, creature) ? ErrorCode::effect_required : ErrorCode::ok;
}

template <EventSink S>
ErrorCode siren(const Board& board, State& state, PlayerId player, const SirenEffect& e, S& sink) {
    if (e.target >= board.sea.size() || state.fleets[e.target].empty() || state.fleets[e.target].owner() == player) {
        return ErrorCode::no_enemy_fleet;
    }
    if (state.fleets[e.target].count() != 1) return ErrorCode::fleet_not_isolated;
    const bool reserve_left = units_in_play(state.fleets, player) < kMaxFleets;
    state.fleets[e.target] = UnitStack{};
    if (reserve_left) {
        if (e.take_from != kNoSea) return ErrorCode::reserve_not_empty;
    } else {
        if (e.take_from >= board.sea.size() || state.fleets[e.take_from].owner() != player ||
            state.fleets[e.take_from].empty()) {
            return ErrorCode::fleet_to_take_needed;
        }
        take_one(state.fleets[e.take_from]);
    }
    state.fleets[e.target] = UnitStack(player, 1);
    emit(sink, CreatureEffect{player, Creature::siren, {e.target, 0, 0}});
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode giant(const Board& board, State& state, PlayerId player, const GiantEffect& e, S& sink) {
    if (e.island < kMaxIslands) {
        if (const ErrorCode error = check_protected(state, e.island); error != ErrorCode::ok) return error;
    }
    if (e.island == 0 || e.island >= kMaxIslands || board.islands[e.island].id != e.island) {
        return ErrorCode::unknown_island;
    }
    if (e.slot >= board.islands[e.island].size) return ErrorCode::bad_slot;
    Building& building = state.buildings[e.island][e.slot];
    if (building == Building::none) return ErrorCode::no_building;
    if (building == Building::metropolis) return ErrorCode::metropolis_untouchable;
    if (building == Building::temple) lose_temples(state, e.island, 1);
    building = Building::none;
    emit(sink, CreatureEffect{player, Creature::giant, {e.island, 0, 0}});
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode cyclops(const Board& board, State& state, PlayerId player, const CyclopsEffect& e, S& sink) {
    if (!owns_island(state, player, e.island)) return ErrorCode::not_your_island;
    if (e.slot >= board.islands[e.island].size) return ErrorCode::bad_slot;
    const Building current = state.buildings[e.island][e.slot];
    if (current == Building::none || current == Building::metropolis) return ErrorCode::no_building;
    if (std::ranges::find(kBasicBuildings, e.building) == kBasicBuildings.end() || e.building == current) {
        return ErrorCode::bad_replacement;
    }
    Buildings buildings = state.buildings;
    buildings[e.island][e.slot] = e.building;
    bool created = false;
    IslandId temple_island = 0;
    if (const ErrorCode error = finish_buildings(board, state, player, buildings, e.metropolis_island, e.remove, created, &temple_island);
        error != ErrorCode::ok) {
        return error;
    }
    commit_buildings(board, state, buildings, created, temple_island);
    if (created) emit(sink, MetropolisCreated{player, e.metropolis_island});
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode sphinx(const Board& board, State& state, PlayerId player, const SphinxEffect& e, S& sink) {
    const unsigned sold = static_cast<unsigned>(e.fleets.size() + e.troops.size()) + e.priests + e.philosophers;
    if (sold < 1) return board.rules.mandatory_effects ? ErrorCode::ok : ErrorCode::nothing_sold;  // facultatif (FAQ)
    PlayerState& me = state.player(player);
    if (e.priests > me.priests) return ErrorCode::not_enough_priests;
    if (e.philosophers > me.philosophers) return ErrorCode::not_enough_philosophers;
    for (const SeaIndex cell : e.fleets) {
        if (cell >= board.sea.size() || state.fleets[cell].empty() || state.fleets[cell].owner() != player) {
            return ErrorCode::no_such_fleet;
        }
        take_one(state.fleets[cell]);
    }
    for (const IslandId island : e.troops) {
        if (island >= kMaxIslands || state.troops[island].empty() || state.troops[island].owner() != player) {
            return ErrorCode::no_such_troop;
        }
        take_one(state.troops[island]);
    }
    me.gold = static_cast<std::uint16_t>(me.gold + kSphinxPrice * sold);
    me.priests = static_cast<std::uint8_t>(me.priests - e.priests);
    me.philosophers = static_cast<std::uint8_t>(me.philosophers - e.philosophers);
    emit(sink, CreatureEffect{player, Creature::sphinx, {static_cast<std::uint16_t>(sold), 0, 0}});
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode harpy(const Board& board, State& state, PlayerId player, const HarpyEffect& e, S& sink) {
    if (e.island < kMaxIslands) {
        if (const ErrorCode error = check_protected(state, e.island); error != ErrorCode::ok) return error;
    }
    if (e.island >= kMaxIslands || state.troops[e.island].empty() ||
        (state.troops[e.island].owner() == player && !board.rules.mandatory_effects)) {  // 1.0.4 : les siennes aussi
        return ErrorCode::no_enemy_troop;
    }
    take_one(state.troops[e.island]);
    emit(sink, CreatureEffect{player, Creature::harpy, {e.island, 0, 0}});
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode griffin(State& state, PlayerId player, const GriffinEffect& e, S& sink) {
    if (!valid_target(state, player, e.target)) return ErrorCode::bad_target;
    PlayerState& victim = state.player(e.target);
    const std::uint16_t fortune = victim.gold;
    const auto loot = static_cast<std::uint16_t>(fortune / 2);
    victim.gold = static_cast<std::uint16_t>(fortune - loot);
    state.player(player).gold = static_cast<std::uint16_t>(state.player(player).gold + loot);
    emit(sink, CreatureEffect{player, Creature::griffin, {loot, e.target, fortune}});
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode satyr(const Board& board, State& state, PlayerId player, const SatyrEffect& e, S& sink) {
    if (!valid_target(state, player, e.target)) return ErrorCode::bad_target;
    PlayerState& victim = state.player(e.target);
    if (victim.philosophers < 1) return ErrorCode::target_has_no_philosopher;
    PlayerState& me = state.player(player);
    unsigned total = me.philosophers + 1U;
    emit(sink, CreatureEffect{player, Creature::satyr, {e.target, 0, 0}});
    if (total == 4) {  // le 4e Philosophe devient une Métropole
        if (e.metropolis_island == 0) return ErrorCode::metropolis_island_needed;
        Buildings buildings = state.buildings;
        if (const ErrorCode error = place_metropolis(board, state, player, e.metropolis_island, buildings);
            error != ErrorCode::ok) {
            return error;
        }
        commit_buildings(board, state, buildings, false);
        emit(sink, MetropolisCreated{player, e.metropolis_island});
        total = 0;
    } else if (e.metropolis_island != 0) {
        return ErrorCode::unexpected_metropolis;
    }
    --victim.philosophers;
    me.philosophers = static_cast<std::uint8_t>(total);
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode dryad(State& state, PlayerId player, const DryadEffect& e, S& sink) {
    if (!valid_target(state, player, e.target)) return ErrorCode::bad_target;
    PlayerState& victim = state.player(e.target);
    if (victim.priests < 1) return ErrorCode::target_has_no_priest;
    --victim.priests;
    ++state.player(player).priests;
    emit(sink, CreatureEffect{player, Creature::dryad, {e.target, 0, 0}});
    return ErrorCode::ok;
}

/// Pégase : des troupes passent d'une île à l'autre, sans chaîne de flottes ni PO. Peut ouvrir un
/// combat (lancé par l'appelant une fois la carte défaussée, comme Python).
template <EventSink S>
ErrorCode pegasus(const Board& board, State& state, PlayerId player, const PegasusEffect& e, S& sink) {
    if (e.destination < kMaxIslands) {
        if (const ErrorCode error = check_protected(state, e.destination); error != ErrorCode::ok) return error;
    }
    if (const ErrorCode error = check_landing(board, state, player, e.origin, e.destination, e.count);
        error != ErrorCode::ok) {
        return error;
    }
    if (const ErrorCode error = check_last_island(board, state, player, e.destination, Landing{e.origin, e.count, true});
        error != ErrorCode::ok) {
        return error;
    }
    land_troops(state, player, e.origin, e.destination, e.count, sink);
    return ErrorCode::ok;
}

/// Pose la figurine ; deux figurines sur la même île s'annulent (les deux cartes sont défaussées), sauf avec
/// la variante `figurines_coexist`. Retourne la figurine annulée par celle-ci, ou `none` si elle reste en jeu.
/// Règles 1.0.4 : l'annulation est annoncée par `FigurinesCancelled` (pas avant, pour les traces figées).
template <EventSink S>
Creature place_figurine(const Board& board, State& state, PlayerId player, Creature creature, IslandId island, S& sink) {
    for (const Figurine& clash : state.figurines) {
        if (clash.island != island || board.rules.figurines_coexist) continue;
        const Creature other = clash.creature;
        SmallVec<Figurine, 4> kept;
        for (const Figurine& f : state.figurines) {
            if (!(f == clash)) kept.push_back(f);
        }
        state.figurines = kept;
        state.creature_discard.push_back(other);
        state.creature_discard.push_back(creature);
        if (board.rules.mandatory_effects) emit(sink, FigurinesCancelled{player, island, creature, other});
        return other;
    }
    state.figurines.push_back(Figurine{creature, player, island});
    return Creature::none;
}

bool known_island(const Board& board, IslandId island) {
    return island != 0 && island < kMaxIslands && board.islands[island].id == island;
}

template <EventSink S>
ErrorCode figurine(const Board& board, State& state, PlayerId player, const FigurineEffect& e, S& sink) {
    if (e.creature != Creature::minotaur && e.creature != Creature::medusa && e.creature != Creature::chiron) {
        return ErrorCode::bad_figurine;
    }
    if (!known_island(board, e.island)) return ErrorCode::unknown_island;
    place_figurine(board, state, player, e.creature, e.island, sink);
    emit(sink, CreatureEffect{player, e.creature, {e.island, 0, 0}});
    return ErrorCode::ok;
}

/// `cell` peut-elle recevoir la flotte de `owner` repoussée depuis `origin` ?
bool push_target_free(const Board& board, const State& state, const std::array<UnitStack, kMaxSea>& fleets,
                      PlayerId owner, SeaIndex origin, SeaIndex cell, std::uint64_t shore) {
    if (cell >= board.sea.size() || ((board.sea_near[origin] >> cell) & 1U) == 0) return false;
    if (((shore >> cell) & 1U) != 0 || cell == state.kraken) return false;
    return fleets[cell].empty() || fleets[cell].owner() == owner;
}

template <EventSink S>
ErrorCode polyphemus(const Board& board, State& state, PlayerId player, const PolyphemusEffect& e, S& sink) {
    if (!known_island(board, e.island)) return ErrorCode::unknown_island;
    const bool stays = place_figurine(board, state, player, Creature::polyphemus, e.island, sink) == Creature::none;
    if (!stays) {
        if (!e.pushes.empty()) return ErrorCode::pushes_without_figurine;
        emit(sink, CreatureEffect{player, Creature::polyphemus, {e.island, 0, 1}});
        return ErrorCode::ok;
    }
    // chaque case occupée du rivage doit être repoussée, une seule fois
    std::uint64_t occupied = 0;
    for (SeaIndex cell = 0; cell < board.sea.size(); ++cell) {
        if (((board.island_shore[e.island] >> cell) & 1U) != 0 && !state.fleets[cell].empty()) {
            occupied |= std::uint64_t{1} << cell;
        }
    }
    std::uint64_t seen = 0;
    for (const Push push : e.pushes) {
        if (push.origin >= board.sea.size() || ((occupied >> push.origin) & 1U) == 0 ||
            ((seen >> push.origin) & 1U) != 0) {
            return ErrorCode::bad_pushes;
        }
        seen |= std::uint64_t{1} << push.origin;
    }
    if (seen != occupied) return ErrorCode::bad_pushes;

    const std::uint64_t shore = polyphemus_shore(board, state);  // avec la figurine qu'on vient de poser
    auto fleets = state.fleets;
    unsigned destroyed = 0;
    for (const Push push : e.pushes) {
        const UnitStack moving = fleets[push.origin];
        fleets[push.origin] = UnitStack{};
        const PlayerId owner = moving.owner();
        if (push.destination == kNoSea) {  // détruite, seulement si aucun déplacement n'est possible
            for (const Hex& n : board.sea[push.origin].neighbors()) {
                const auto neighbour = board.sea_index(n);
                if (neighbour && push_target_free(board, state, fleets, owner, push.origin, *neighbour, shore)) {
                    return ErrorCode::push_possible;
                }
            }
            destroyed += moving.count();
            continue;
        }
        if (!push_target_free(board, state, fleets, owner, push.origin, push.destination, shore)) {
            return ErrorCode::bad_push_destination;
        }
        fleets[push.destination] =
            UnitStack(owner, static_cast<std::uint8_t>(fleets[push.destination].count() + moving.count()));
    }
    state.fleets = fleets;
    emit(sink, CreatureEffect{player, Creature::polyphemus, {e.island, static_cast<std::uint16_t>(destroyed), 0}});
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode kraken(const Board& board, State& state, PlayerId player, const KrakenEffect& e, S& sink) {
    SeaIndex here = e.start;
    if (here >= board.sea.size()) return ErrorCode::not_a_sea;
    for (const SeaIndex cell : e.path) {
        if (cell >= board.sea.size()) return ErrorCode::not_a_sea;
        if (((board.sea_near[here] >> cell) & 1U) == 0) return ErrorCode::not_adjacent_path;
        here = cell;
    }
    if (e.path.size() > state.player(player).gold) return ErrorCode::not_enough_gold;  // 1 PO par case d'avance
    spend(state, player, static_cast<std::uint8_t>(e.path.size()));
    unsigned killed = 0;
    const auto sink_fleets = [&](SeaIndex cell) {
        killed += state.fleets[cell].count();
        state.fleets[cell] = UnitStack{};
    };
    sink_fleets(e.start);
    for (const SeaIndex cell : e.path) sink_fleets(cell);
    state.kraken = here;
    emit(sink, CreatureEffect{player, Creature::kraken, {here, static_cast<std::uint16_t>(killed), 0}});
    return ErrorCode::ok;
}

/// Sylphe : jusqu'à 10 déplacements d'une case, sans PO, appliqués dans l'ordre sur une copie. Les
/// navires n'entrent pas sur le rivage d'un Polyphème (anciennes règles : ils le traversent sans y
/// rester) ; un combat ne peut venir que du dernier déplacement.
/// Variante (Rules::zephyr_jump) : un seul déplacement, `count` navires d'une case vers une case à au
/// plus 10 cases, sans ramassage ni dépôt. Le chemin, un plus court par recherche en largeur, évite le
/// Kraken et ne traverse pas de flotte adverse (l'arrivée sur une flotte adverse ouvre un combat) ni,
/// sauf anciennes règles, le rivage d'un Polyphème.
template <EventSink S>
ErrorCode sylph_jump(const Board& board, State& state, PlayerId player, const SylphEffect& e, S& sink) {
    if (e.moves.empty() && board.rules.mandatory_effects) return ErrorCode::ok;  // facultatif (FAQ)
    if (e.moves.size() != 1) return ErrorCode::bad_step_count;
    const SylphMove move = e.moves[0];
    if (move.from >= board.sea.size() || move.to >= board.sea.size()) return ErrorCode::not_a_sea;
    const UnitStack here = state.fleets[move.from];
    if (here.empty() || here.owner() != player) return ErrorCode::no_fleet_here;
    if (move.count < 1 || move.count > here.count()) return ErrorCode::not_enough_units;
    if (move.to == move.from) return ErrorCode::bad_step_count;
    if (move.to == state.kraken) return ErrorCode::forbidden_sea;
    const UnitStack occupant = state.fleets[move.to];
    const bool battle = !occupant.empty() && occupant.owner() != player;
    const std::uint64_t forbidden = forbidden_seas(board, state);
    if (((forbidden >> move.to) & 1U) != 0 && (!battle || board.rules.polyphemus_blocks_passage)) {
        return ErrorCode::forbidden_sea;
    }
    const std::uint64_t wall = board.rules.polyphemus_blocks_passage ? forbidden : 0;

    std::array<SeaIndex, kMaxSea> parent{};
    std::array<std::uint8_t, kMaxSea> depth{};
    std::array<SeaIndex, kMaxSea> queue{};
    std::uint64_t seen = std::uint64_t{1} << move.from;
    std::size_t head = 0, tail = 0;
    queue[tail++] = move.from;
    while (head < tail && ((seen >> move.to) & 1U) == 0) {
        const SeaIndex cur = queue[head++];
        if (depth[cur] >= kSylphMoves) continue;
        const UnitStack there = state.fleets[cur];
        if (cur != move.from && !there.empty() && there.owner() != player) continue;  // on n'y passe pas
        for (const SeaIndex next : board.sea_adj[cur]) {
            if (next == kNoSea || next == state.kraken || (((seen | wall) >> next) & 1U) != 0) continue;
            seen |= std::uint64_t{1} << next;
            parent[next] = cur;
            depth[next] = static_cast<std::uint8_t>(depth[cur] + 1);
            queue[tail++] = next;
        }
    }
    if (((seen >> move.to) & 1U) == 0) return ErrorCode::out_of_reach;

    FleetsMoved moved{player, move.from, {}};
    std::array<SeaIndex, kSylphMoves> path{};
    const std::size_t length = depth[move.to];
    SeaIndex cell = move.to;
    for (std::size_t k = length; k > 0; --k, cell = parent[cell]) path[k - 1] = cell;
    for (std::size_t k = 0; k < length; ++k) moved.path.push_back(path[k]);

    remove_fleets(state.fleets, move.from, move.count);
    if (!battle) add_fleets(state.fleets, move.to, player, move.count);
    emit(sink, moved);
    if (battle) {
        state.battle = Battle{BattleKind::sea, move.to, player, move.count, occupant.owner(), 0};
        emit(sink, BattleStarted{BattleKind::sea, move.to, player, move.count, occupant.owner()});
    }
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode sylph(const Board& board, State& state, PlayerId player, const SylphEffect& e, S& sink) {
    if (board.rules.zephyr_jump) return sylph_jump(board, state, player, e, sink);
    if (e.moves.empty()) return board.rules.mandatory_effects ? ErrorCode::ok : ErrorCode::bad_step_count;  // facultatif
    const std::uint64_t forbidden = forbidden_seas(board, state);
    std::array<UnitStack, kMaxSea> fleets = state.fleets;
    std::uint64_t visited = 0;  // cases où nos navires sont arrivés
    Battle battle{};
    for (std::size_t index = 0; index < e.moves.size(); ++index) {
        const SylphMove move = e.moves[index];
        if (move.from >= board.sea.size() || move.to >= board.sea.size()) return ErrorCode::not_a_sea;
        const UnitStack here = fleets[move.from];
        if (here.empty() || here.owner() != player) return ErrorCode::no_fleet_here;
        if (move.count < 1 || move.count > here.count()) return ErrorCode::not_enough_units;
        if (((board.sea_near[move.from] >> move.to) & 1U) == 0) return ErrorCode::not_adjacent;
        if (move.to == state.kraken) return ErrorCode::forbidden_sea;
        if (board.rules.polyphemus_blocks_passage && ((forbidden >> move.to) & 1U) != 0) {
            return ErrorCode::forbidden_sea;  // pas même en passant
        }
        remove_fleets(fleets, move.from, move.count);
        const UnitStack occupant = fleets[move.to];
        if (!occupant.empty() && occupant.owner() != player) {
            if (index + 1 != e.moves.size()) return ErrorCode::sylph_battle_not_last;
            battle = Battle{BattleKind::sea, move.to, player, move.count, occupant.owner(), 0};
        } else {
            add_fleets(fleets, move.to, player, move.count);
            visited |= std::uint64_t{1} << move.to;
        }
    }
    for (std::uint64_t cells = visited & forbidden; cells != 0; cells &= cells - 1) {
        const auto cell = static_cast<SeaIndex>(std::countr_zero(cells));
        if (!fleets[cell].empty() && fleets[cell].owner() == player) return ErrorCode::forbidden_sea;
    }
    state.fleets = fleets;
    for (const SylphMove& move : e.moves) emit(sink, FleetsMoved{player, move.from, {move.to}});
    if (battle.kind != BattleKind::none) {
        state.battle = battle;
        emit(sink, BattleStarted{BattleKind::sea, battle.where, player, battle.attackers, battle.defender});
    }
    return ErrorCode::ok;
}

template <EventSink S, class E>
ErrorCode apply_effect(const Board& board, State& state, PlayerId player, const E& effect, Rng& rng, S& sink);

/// Chimère : joue l'effet d'une carte de la défausse, puis remélange pioche, défausse et Chimère.
template <EventSink S>
ErrorCode chimera(const Board& board, State& state, PlayerId player, const ChimeraEffect& e, Rng& rng, S& sink) {
    if (e.pick == Creature::chimera || e.pick == Creature::none) return ErrorCode::effect_mismatch;
    std::size_t at = 0;
    while (at < state.creature_discard.size() && state.creature_discard[at] != e.pick) ++at;
    if (at == state.creature_discard.size()) return ErrorCode::not_in_discard;
    if (e.effect.kind() == EffectKind::nothing) {  // carte copiée sans effet possible (choix libre, 1.0.4)
        if (const ErrorCode error = no_effect_allowed(board, state, player, e.pick); error != ErrorCode::ok) return error;
    } else if (effect_creature(e.effect) != e.pick) {
        return ErrorCode::effect_mismatch;
    }
    state.creature_discard.erase(at);

    if (const ErrorCode error = apply_effect(board, state, player, e.effect, rng, sink); error != ErrorCode::ok) {
        return error;
    }
    // la carte copiée revient dans la défausse (sauf si sa figurine reste en jeu), puis tout est remélangé
    const bool on_board = std::ranges::any_of(state.figurines, [&](const Figurine& f) { return f.creature == e.pick; });
    if (!board.rules.chimera_reshuffle) {  // variante : carte copiée et Chimère retournent à la défausse
        if (!state.creature_discard.contains(e.pick) && !on_board) state.creature_discard.push_back(e.pick);
        state.creature_discard.push_back(Creature::chimera);
        return ErrorCode::ok;
    }
    SmallVec<Creature, kCreatureCount> pool = state.creature_draw;
    for (const Creature card : state.creature_discard) pool.push_back(card);
    if (!state.creature_discard.contains(e.pick) && !on_board) pool.push_back(e.pick);
    pool.push_back(Creature::chimera);
    shuffle(rng, pool.span());
    state.creature_draw = pool;
    state.creature_discard.clear();
    return ErrorCode::ok;
}

template <EventSink S, class E>
ErrorCode apply_effect(const Board& board, State& state, PlayerId player, const E& effect, Rng& rng, S& sink) {
    switch (effect.kind()) {
        case EffectKind::fates: {
            const std::uint16_t gain = income(board, state, player);
            state.player(player).gold = static_cast<std::uint16_t>(state.player(player).gold + gain);
            emit(sink, CreatureEffect{player, Creature::fates, {gain, 0, 0}});
            return ErrorCode::ok;
        }
        case EffectKind::siren: return siren(board, state, player, effect.template get<SirenEffect>(), sink);
        case EffectKind::pegasus: return pegasus(board, state, player, effect.template get<PegasusEffect>(), sink);
        case EffectKind::giant: return giant(board, state, player, effect.template get<GiantEffect>(), sink);
        case EffectKind::cyclops: return cyclops(board, state, player, effect.template get<CyclopsEffect>(), sink);
        case EffectKind::sphinx: return sphinx(board, state, player, effect.template get<SphinxEffect>(), sink);
        case EffectKind::harpy: return harpy(board, state, player, effect.template get<HarpyEffect>(), sink);
        case EffectKind::griffin: return griffin(state, player, effect.template get<GriffinEffect>(), sink);
        case EffectKind::satyr: return satyr(board, state, player, effect.template get<SatyrEffect>(), sink);
        case EffectKind::dryad: return dryad(state, player, effect.template get<DryadEffect>(), sink);
        case EffectKind::sylph: return sylph(board, state, player, effect.template get<SylphEffect>(), sink);
        case EffectKind::figurine: return figurine(board, state, player, effect.template get<FigurineEffect>(), sink);
        case EffectKind::polyphemus: return polyphemus(board, state, player, effect.template get<PolyphemusEffect>(), sink);
        case EffectKind::kraken: return kraken(board, state, player, effect.template get<KrakenEffect>(), sink);
        case EffectKind::nothing: return ErrorCode::ok;  // autorisé par l'appelant (`no_effect_allowed`)
        case EffectKind::chimera:
            if constexpr (std::same_as<E, Effect>) {
                return chimera(board, state, player, effect.template get<ChimeraEffect>(), rng, sink);
            } else {
                return ErrorCode::effect_mismatch;  // la Chimère n'en copie pas une autre
            }
    }
    return ErrorCode::not_implemented;
}

template <EventSink S>
ErrorCode buy_creature(const Board& board, State& state, const BuyCreature& a, Rng& rng, S& sink) {
    const Acting who = acting_god(state, a.player);
    if (who.error != ErrorCode::ok) return who.error;
    if (who.god == God::apollo) return ErrorCode::wrong_god;  // Apollon ne permet pas d'appeler une créature
    if (a.slot >= kSlotCosts.size()) return ErrorCode::bad_track_slot;
    const Creature creature = state.creature_track[a.slot];
    if (creature == Creature::none) return ErrorCode::empty_track_slot;
    const bool no_effect = a.effect.kind() == EffectKind::nothing;
    if (no_effect) {
        if (const ErrorCode error = no_effect_allowed(board, state, a.player, creature); error != ErrorCode::ok) return error;
    } else if (effect_creature(a.effect) != creature) {
        return ErrorCode::effect_mismatch;
    }

    // Prix de la case après les réductions de Temple encore disponibles ce tour (au moins 1 PO).
    const unsigned base = kSlotCosts[a.slot];
    const unsigned cost = creature_cost(board, state, a.player, a.slot);
    if (cost > state.player(a.player).gold) return ErrorCode::not_enough_gold;

    // L'effet peut échouer après avoir tout modifié : on travaille sur une copie.
    State work = state;
    BufferSink<96> events;
    std::uint8_t& used = board.rules.temple_once_per_cycle ? work.player(a.player).temples_used : work.turn.temple_discount_used;
    used = static_cast<std::uint8_t>(used + (base - cost));
    spend(work, a.player, static_cast<std::uint8_t>(cost));
    work.creature_track[a.slot] = Creature::none;
    emit(events, CreatureBought{a.player, creature, a.slot, static_cast<std::uint8_t>(cost)});
    if (const ErrorCode error = apply_effect(board, work, a.player, a.effect, rng, events); error != ErrorCode::ok) {
        return error;
    }
    // La Chimère se remélange elle-même ; les figurines d'île gardent leur carte en jeu.
    const bool island_figurine = creature == Creature::minotaur || creature == Creature::medusa ||
                                 creature == Creature::chiron || creature == Creature::polyphemus;
    if (no_effect && creature == Creature::chimera && board.rules.chimera_reshuffle) {
        // Chimère sans effet (défausse vide) : elle se remélange quand même avec la pioche
        work.creature_draw.push_back(Creature::chimera);
        shuffle(rng, work.creature_draw.span());
    } else if (a.effect.kind() != EffectKind::chimera && !island_figurine) {
        work.creature_discard.push_back(creature);
    }
    state = work;
    events.flush(sink);
    // un Pégase qui entre chez un adversaire ouvre un combat : le premier assaut se joue maintenant
    if (state.battle.kind != BattleKind::none) run_assaults(board, state, rng, sink);
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode replace_creature(State& state, const ReplaceCreature& a, Rng& rng, S& sink) {
    const Acting who = acting_god(state, a.player);
    if (who.error != ErrorCode::ok) return who.error;
    if (who.god != God::zeus) return ErrorCode::wrong_god;
    if (a.slot >= kSlotCosts.size()) return ErrorCode::bad_track_slot;
    const Creature old = state.creature_track[a.slot];
    if (old == Creature::none) return ErrorCode::empty_track_slot;

    auto draw = state.creature_draw;
    auto discard = state.creature_discard;
    discard.push_back(old);
    if (draw.empty()) {  // pioche vide : la défausse (avec l'ancienne) est remélangée
        draw = discard;
        shuffle(rng, draw.span());
        discard.clear();
    }
    Creature drawn = Creature::none;
    if (!draw.empty()) {
        drawn = draw.front();
        draw.pop_front();
    }
    if (kReplaceCost > state.player(a.player).gold) return ErrorCode::not_enough_gold;

    spend(state, a.player, kReplaceCost);
    state.creature_track[a.slot] = drawn;
    state.creature_draw = draw;
    state.creature_discard = discard;
    emit(sink, TrackReplaced{a.player, a.slot, old, drawn});
    return ErrorCode::ok;
}

// --- décisions de combat -----------------------------------------------------------------------

ErrorCode deciding_battle(const State& state, PlayerId player) {
    if (state.phase != Phase::actions) return ErrorCode::not_actions_phase;
    if (state.battle.kind == BattleKind::none) return ErrorCode::no_battle;
    if (state.battle.deciding != player) return ErrorCode::not_deciding;
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode stand(const Board& board, State& state, const Stand& a, Rng& rng, S& sink) {
    if (const ErrorCode error = deciding_battle(state, a.player); error != ErrorCode::ok) return error;
    if (const PlayerId following = next_decider(board, state, state.battle, a.player); following != 0) {
        offer_retreat(board, state, following, sink);
        return ErrorCode::ok;
    }
    state.battle.deciding = 0;
    run_assaults(board, state, rng, sink);
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode retreat(const Board& board, State& state, const Retreat& a, S& sink) {
    if (const ErrorCode error = deciding_battle(state, a.player); error != ErrorCode::ok) return error;
    const Battle battle = state.battle;
    const std::uint8_t to = battle.kind == BattleKind::sea ? a.sea : a.island;
    const Options options = valid_retreats(board, state, battle, a.player);
    if (std::ranges::find(options, to) == options.end()) return ErrorCode::bad_retreat;

    const bool attacker_retreats = a.player == battle.attacker;
    const std::uint8_t units = attacker_retreats ? battle.attackers : defenders_left(state, battle);
    const std::span<UnitStack> stacks =
        battle.kind == BattleKind::sea ? std::span<UnitStack>(state.fleets) : std::span<UnitStack>(state.troops);
    // le défenseur quitte la case : `occupy` la donne ensuite à l'attaquant, rien à effacer ici
    stacks[to] = UnitStack(a.player, static_cast<std::uint8_t>(stacks[to].count() + units));

    emit(sink, Retreated{battle.kind, a.player, to});
    PlayerId winner = 0;
    if (attacker_retreats) {
        winner = battle.defender;
        state.battle = {};
    } else {
        winner = battle.attacker;
        occupy(state, battle, battle.attacker, battle.attackers);
    }
    emit(sink, BattleEnded{battle.kind, battle.where, winner, EndedBy::retreat});
    return ErrorCode::ok;
}

// --- Métropole après une conquête ------------------------------------------------------------

/// Après une action réussie, sans combat ouvert : un joueur qui vient de prendre une île
/// (débarquement, combat gagné ou retraite du défenseur, Pégase… : toute île dont le propriétaire a
/// changé pendant l'action) et possède ainsi les 4 types de bâtiments doit fonder une Métropole.
/// Les voies « économiques » (`Build`, Cyclope) la fondent elles-mêmes. Le choix (île, bâtiments
/// retirés) revient au joueur : on arme `pending_metropolis`. Seule une prise d'île arme le verrou :
/// une position préparée où un joueur aurait déjà les 4 types (traces figées) ne bloque pas la partie.
void arm_pending_metropolis(const Board& board, State& state,
                            const std::array<PlayerId, kMaxIslands>& owners_before) {
    if (state.pending_metropolis != 0 || state.battle.kind != BattleKind::none || state.phase == Phase::finished) {
        return;
    }
    for (const IslandId island : board.island_ids) {
        const PlayerId taker = state.island_owner[island];
        if (taker == 0 || taker == owners_before[island]) continue;
        if (has_all_types(board, state, taker, state.buildings)) {
            state.pending_metropolis = taker;
            return;
        }
    }
}

/// Après une action réussie (règles 1.0.4) : une conquête de dernière île (un joueur n'a plus d'île, prise
/// par `taker`) marque l'attaquant pour le reste de son tour (§7) ; si la preuve ne tient qu'avec la piste
/// vidée, il doit acheter les créatures restantes (§6.2, armé une fois le combat fini). La vérification au
/// débarquement a déjà garanti qu'un plan d'achats existe. L'obligation tombe quand la piste est vide.
void after_last_island(const Board& board, State& state, const std::array<PlayerId, kMaxIslands>& owners_before) {
    if (!board.rules.last_island_proof || state.phase != Phase::actions) return;
    for (const IslandId island : board.island_ids) {
        const PlayerId was = owners_before[island];
        const PlayerId now = state.island_owner[island];
        if (was == 0 || now == 0 || now == was || owned_island_count(board, state, was) != 0) continue;
        state.last_island_attacker = now;
        break;
    }
    const auto track_empty = [&] {
        return std::ranges::all_of(state.creature_track, [](Creature c) { return c == Creature::none; });
    };
    const PlayerId attacker = state.last_island_attacker;
    if (attacker != 0 && state.battle.kind == BattleKind::none && !track_empty() &&
        state.action_order[state.action_cursor].player == attacker) {
        State probe = state;
        probe.last_island_attacker = 0;
        probe.pending_clear_track = 0;
        if (last_island_certificate(board, probe, attacker).allowed) {
            // la preuve tient avec ce qui reste sur la piste : plus rien n'est imposé (sinon une carte
            // impayable mais inoffensive bloquerait la fin du tour)
            state.pending_clear_track = 0;
        } else if (state.pending_clear_track == 0 && clear_plan_exists(board, probe, attacker)) {
            // armé seulement s'il existe un plan dans l'état réel (vérifié avant le combat sur l'état
            // supposé) : une obligation impossible bloquerait la partie
            state.pending_clear_track = attacker;
        }
    }
    if (state.pending_clear_track != 0 && track_empty()) state.pending_clear_track = 0;
}

/// Fonde la Métropole due après une conquête : mêmes choix et mêmes règles que `Build`.
template <EventSink S>
ErrorCode found_metropolis(const Board& board, State& state, const FoundMetropolis& a, S& sink) {
    if (state.pending_metropolis == 0) return ErrorCode::no_metropolis_pending;
    if (a.player != state.pending_metropolis) return ErrorCode::wrong_player;
    Buildings buildings = state.buildings;
    bool created = false;
    IslandId temple_island = 0;
    if (const ErrorCode error =
            finish_buildings(board, state, a.player, buildings, a.metropolis_island, a.remove, created, &temple_island);
        error != ErrorCode::ok) {
        return error;
    }
    if (!created) return ErrorCode::no_metropolis_pending;  // état incohérent : les 4 types ne sont plus là

    commit_buildings(board, state, buildings, true, temple_island);
    state.pending_metropolis = 0;
    emit(sink, MetropolisCreated{a.player, a.metropolis_island});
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
    state.last_island_attacker = 0;  // la preuve n'encadre que la fin du tour de l'attaquant (§7)
    if (state.action_cursor == state.action_order.size()) {
        end_cycle(board, state, rng, sink);
    } else {
        // Les figurines d'île partent au premier tour de leur propriétaire dans le cycle : à 2 joueurs,
        // son second tour ne les retire pas (aide de jeu officielle ; règles 1.0.2 et avant : à chaque tour).
        const PlayerId next = state.action_order[state.action_cursor].player;
        bool first_turn = true;
        if (board.rules.figurines_until_first_turn) {
            for (std::size_t i = 0; i < state.action_cursor; ++i) {
                if (state.action_order[i].player == next) first_turn = false;
            }
        }
        if (first_turn) release_figurines(state, next);
    }
    return ErrorCode::ok;
}

template <EventSink S>
ErrorCode dispatch(const Board& board, State& state, const Action& action, Rng& rng, S& sink) {
    switch (action.kind()) {
        case ActionKind::place_bid: return place_bid(board, state, action.get<PlaceBid>(), sink);
        case ActionKind::end_turn: return end_turn(board, state, action.get<EndTurn>(), rng, sink);
        case ActionKind::recruit_fleets: return recruit_fleets(board, state, action.get<RecruitFleets>(), rng, sink);
        case ActionKind::recruit_troops: return recruit_troops(state, action.get<RecruitTroops>(), sink);
        case ActionKind::recruit_priests: return recruit_priests(board, state, action.get<RecruitPriests>(), sink);
        case ActionKind::recruit_philosophers:
            return recruit_philosophers(board, state, action.get<RecruitPhilosophers>(), sink);
        case ActionKind::build: return build(board, state, action.get<Build>(), sink);
        case ActionKind::move_fleets: return move_fleets(board, state, action.get<MoveFleets>(), rng, sink);
        case ActionKind::move_troops: return move_troops(board, state, action.get<MoveTroops>(), rng, sink);
        case ActionKind::retreat: return retreat(board, state, action.get<Retreat>(), sink);
        case ActionKind::stand: return stand(board, state, action.get<Stand>(), rng, sink);
        case ActionKind::buy_creature: return buy_creature(board, state, action.get<BuyCreature>(), rng, sink);
        case ActionKind::replace_creature: return replace_creature(state, action.get<ReplaceCreature>(), rng, sink);
        case ActionKind::found_metropolis:
            return found_metropolis(board, state, action.get<FoundMetropolis>(), sink);
    }
    return ErrorCode::not_implemented;
}

}  // namespace

template <EventSink S>
std::expected<State, ErrorCode> new_game(const Board& board, Rng& rng, S& sink) {
    if (board.players < 2) return std::unexpected(ErrorCode::too_few_players);

    State state;
    state.player_count = board.players;
    for (std::size_t i = 0; i < board.players; ++i) state.players[i].gold = kStartingGold;
    // Départ N de la carte -> joueur seat_of[N] : tiré au sort (`Rules::shuffle_starts`), sinon N.
    std::array<PlayerId, kMaxPlayers + 1> seat_of{};
    for (PlayerId id = 0; id <= board.players; ++id) seat_of[id] = id;
    if (board.rules.shuffle_starts) shuffle(rng, std::span(seat_of).subspan(1, board.players));
    for (const IslandId id : board.island_ids) state.island_owner[id] = seat_of[board.islands[id].owner];
    for (const auto& [player, island] : board.armies) {
        state.island_owner[island] = seat_of[player];
        state.troops[island] = UnitStack(seat_of[player], 1);
    }
    for (const auto& [player, cell] : board.fleets) state.fleets[cell] = UnitStack(seat_of[player], 1);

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
    // Une Métropole est due après une conquête : rien d'autre tant qu'elle n'est pas fondée.
    if (state.pending_metropolis != 0 && action.kind() != ActionKind::found_metropolis) {
        return ErrorCode::metropolis_pending;
    }
    // Dernière île prise : l'attaquant achète d'abord les créatures restantes de la piste (§6.2).
    if (state.pending_clear_track != 0 && action.kind() != ActionKind::buy_creature &&
        action.kind() != ActionKind::found_metropolis) {
        return ErrorCode::clear_track_pending;
    }
    // Après la prise d'une dernière île, chaque action de l'attaquant dans ce tour doit garder la preuve
    // (§7). On la joue d'abord sur une copie, avec une copie du hasard : un refus ne change rien.
    if (board.rules.last_island_proof && state.last_island_attacker != 0 && state.phase == Phase::actions &&
        state.battle.kind == BattleKind::none && action.kind() != ActionKind::end_turn &&
        state.action_order[state.action_cursor].player == state.last_island_attacker) {
        const PlayerId attacker = state.last_island_attacker;
        State probe = state;
        const auto dice = rng.clone();
        NullSink quiet;
        const std::array<PlayerId, kMaxIslands> owners = probe.island_owner;
        if (dispatch(board, probe, action, *dice, quiet) == ErrorCode::ok) {  // sinon : la vraie action renvoie l'erreur
            arm_pending_metropolis(board, probe, owners);
            if (probe.battle.kind != BattleKind::none) return ErrorCode::last_island;  // pas de nouveau combat (prudent)
            probe.pending_clear_track = 0;
            probe.last_island_attacker = 0;
            if (!last_island_verdict(board, probe, attacker).allowed) return ErrorCode::last_island;
        }
    }
    const std::array<PlayerId, kMaxIslands> owners_before = state.island_owner;
    const ErrorCode code = dispatch(board, state, action, rng, sink);
    if (code != ErrorCode::ok) return code;
    arm_pending_metropolis(board, state, owners_before);
    after_last_island(board, state, owners_before);
    return code;
}

template std::expected<State, ErrorCode> new_game<NullSink>(const Board&, Rng&, NullSink&);
template std::expected<State, ErrorCode> new_game<EventLog>(const Board&, Rng&, EventLog&);
template ErrorCode apply<NullSink>(const Board&, State&, const Action&, Rng&, NullSink&);
template ErrorCode apply<EventLog>(const Board&, State&, const Action&, Rng&, EventLog&);

}  // namespace iraklia
