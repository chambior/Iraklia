#include "iraklia/bots/offerings.hpp"

#include <algorithm>
#include <bit>

#include "iraklia/cycle.hpp"
#include "iraklia/queries.hpp"

namespace iraklia::bots {

namespace {

constexpr unsigned kAllTypes = 0b1111;

unsigned bit_of(Building type) { return 1U << (static_cast<unsigned>(type) - 1U); }

/// Les types de bâtiments (hors Métropole) que le joueur possède, en masque de bits.
unsigned owned_types(const Board& board, const State& state, PlayerId player) {
    unsigned mask = 0;
    for (const IslandId island : board.island_ids) {
        if (state.island_owner[island] != player) continue;
        for (std::size_t slot = 0; slot < board.islands[island].size; ++slot) {
            const Building built = state.buildings[island][slot];
            if (built != Building::none && built != Building::metropolis) mask |= bit_of(built);
        }
    }
    return mask;
}

/// Le bâtiment que le dieu permet de construire (Apollon : aucun).
Building building_of(God god) {
    switch (god) {
        case God::poseidon: return Building::port;
        case God::ares: return Building::fortress;
        case God::zeus: return Building::temple;
        case God::athena: return Building::university;
        case God::apollo: break;
    }
    return Building::none;
}

bool key_creature(Creature creature) {
    return creature == Creature::pegasus || creature == Creature::cyclops || creature == Creature::satyr ||
           creature == Creature::chimera;
}

/// Un coefficient entre 0 et 1 : 1 au début de la partie, 0 vers le cycle 6.
double earliness(const State& state) { return std::clamp((6.0 - static_cast<double>(state.cycle)) / 6.0, 0.0, 1.0); }
double lateness(const State& state) { return std::clamp(static_cast<double>(state.cycle) / 8.0, 0.0, 1.0); }

}  // namespace

unsigned metropolises_with(const Board& board, const State& state, PlayerId player, God god) {
    const PlayerState& me = state.player(player);
    unsigned count = 0;
    const Building type = building_of(god);
    if (type != Building::none && me.gold >= 2) {
        const unsigned owned = owned_types(board, state, player);
        if ((owned | bit_of(type)) == kAllTypes && (owned & bit_of(type)) == 0) ++count;  // le dernier type
    }
    if (god == God::athena) {  // 1 Philosophe gratuit, un 2e pour 4 PO ; le 4e devient une Métropole
        if (me.philosophers + 1U >= 4U) {
            ++count;
        } else if (me.philosophers + 2U >= 4U && me.gold >= 4) {
            ++count;
        }
    }
    return count;
}

double god_value(const Board& board, const State& state, PlayerId me, God god, const Weights& w) {
    const PlayerState& self = state.player(me);
    double value = 0;

    // Les Métropoles : presque la victoire, et la victoire si elles suffisent.
    const unsigned gained = metropolises_with(board, state, me, god);
    if (gained > 0) {
        const bool wins = metropolis_count(board, state, me) + gained >= metropolises_to_win(state);
        value += gained * w.metropolis * (wins ? 4.0 : 1.0);
    }

    unsigned islands = 0;
    for (const IslandId island : board.island_ids) islands += state.island_owner[island] == me ? 1U : 0U;
    const unsigned income_now = income(board, state, me);
    const unsigned owned = owned_types(board, state, me);
    const Building type = building_of(god);
    if (type != Building::none && (owned & bit_of(type)) == 0 && self.gold >= 2) {
        value += w.building_type + w.building;  // un type de plus vers les 4
    }

    switch (god) {
        case God::apollo:
            value += (islands <= 1 ? 4.0 : 1.0) * w.gold;
            if (state.apollo_order.empty()) value += w.income;  // le premier à Apollon bénit une île
            break;
        case God::poseidon: {
            unsigned fleets = 0;
            for (const UnitStack& stack : state.fleets) fleets += stack.owner() == me ? stack.count() : 0U;
            value += w.fleet * std::min(3U, 8U > fleets ? 8U - fleets : 0U) * 0.7;
            value *= 1.0 + w.early * earliness(state);
            value /= 1.0 + w.rich * static_cast<double>(income_now > 5U ? income_now - 5U : 0U);
            break;
        }
        case God::ares: {
            unsigned troops = 0;
            for (const UnitStack& stack : state.troops) troops += stack.owner() == me ? stack.count() : 0U;
            value += w.troop * std::min(3U, 8U > troops ? 8U - troops : 0U) * 0.9;
            const Threat threat = conquest_threat(board, state, me);
            if (threat.via_ares) value += w.threat_bid * (threat.winning ? 2.0 : 1.0);
            value *= 1.0 + w.early * earliness(state);
            break;
        }
        case God::zeus: {
            value += w.priest;
            {  // une grosse armée face à une cité plus faible, sans Pégase en vue : Zeus fait tourner la piste
                const Threat threat = conquest_threat(board, state, me);
                if (threat.weaker_target && !threat.via_pegasus && threat.biggest_army >= 4) value += w.threat_bid * 0.5;
            }
            for (std::size_t slot = 0; slot < state.creature_track.size(); ++slot) {
                const Creature creature = state.creature_track[slot];
                if (creature != Creature::none && key_creature(creature) &&
                    creature_cost(board, state, me, static_cast<std::uint8_t>(slot)) <= self.gold) {
                    value += w.creature_pull;
                }
            }
            value *= 1.0 + w.late * lateness(state);
            break;
        }
        case God::athena:
            value += w.philosopher;
            value *= 1.0 + w.late * lateness(state);
            break;
    }

    // Priver les adversaires : ce qu'ils obtiendraient de ce dieu, pondéré par `denial`.
    for (PlayerId other = 1; other <= state.player_count; ++other) {
        if (other == me) continue;
        const unsigned theirs = metropolises_with(board, state, other, god);
        if (theirs == 0) continue;
        const bool wins = metropolis_count(board, state, other) + theirs >= metropolises_to_win(state);
        value += w.denial * theirs * w.metropolis * (wins ? 4.0 : 1.0);
    }
    return value;
}

double bid_score(const Board& board, const State& state, const PlaceBid& bid, const Weights& w) {
    const PlayerId me = bid.player;
    const double value = god_value(board, state, me, bid.god, w);
    if (bid.god == God::apollo) return value;  // gratuit, partagé : on le garde
    const double hold = std::clamp(w.hold_base + w.hold_slope * bid.amount, 0.0, 1.0);
    const double paid = offering_cost(state.player(me), bid.amount);
    return hold * value - w.bid_cost * w.gold * paid;
}

}  // namespace iraklia::bots
