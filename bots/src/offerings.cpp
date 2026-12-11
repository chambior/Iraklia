#include "iraklia/bots/offerings.hpp"

#include <algorithm>
#include <bit>
#include <functional>
#include <vector>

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

unsigned metropolises_to_win(const State& state) { return state.player_count == 2 ? 3U : 2U; }

bool key_creature(Creature creature) {
    return creature == Creature::pegasus || creature == Creature::cyclops || creature == Creature::satyr ||
           creature == Creature::chimera;
}

/// Un coefficient entre 0 et 1 : 1 au début de la partie, 0 vers le cycle 6.
double earliness(const State& state) { return std::clamp((6.0 - static_cast<double>(state.cycle)) / 6.0, 0.0, 1.0); }
double lateness(const State& state) { return std::clamp(static_cast<double>(state.cycle) / 8.0, 0.0, 1.0); }

/// Poséidon : les cornes en mer qu'on peut prendre dans le tour (3 au plus). Les flottes partent de
/// nos cases ou d'une case recrutée près de nos îles et avancent de 3 cases ; une corne tenue par un
/// adversaire se prend en se battant, si notre plus grosse flotte (+2 recrues) le dépasse.
double sea_grab(const Board& board, const State& state, PlayerId me, const Weights& w) {
    const std::uint64_t mine = fleet_mask(board, state, me);
    const std::uint64_t blocked = forbidden_seas(board, state);
    std::uint64_t enemy = 0;
    unsigned biggest = 0;
    for (std::size_t sea = 0; sea < board.sea.size(); ++sea) {
        const UnitStack& stack = state.fleets[sea];
        if (stack.count() == 0) continue;
        if (stack.owner() == me) biggest = std::max<unsigned>(biggest, stack.count());
        else enemy |= std::uint64_t{1} << sea;
    }
    std::uint64_t reach = mine;
    for (const IslandId island : board.island_ids)
        if (state.island_owner[island] == me) reach |= board.island_shore[island];
    reach &= ~blocked;
    for (int step = 0; step < 3; ++step) {
        std::uint64_t next = reach;
        for (std::uint64_t from = reach & ~enemy; from != 0; from &= from - 1)
            next |= board.sea_near[static_cast<std::size_t>(std::countr_zero(from))];
        reach = next & ~blocked;
    }
    const std::uint64_t horns = board.horns_at_sea.to_ullong() & reach & ~mine;
    std::vector<double> gains;
    for (std::uint64_t left = horns; left != 0; left &= left - 1) {
        const auto sea = static_cast<std::size_t>(std::countr_zero(left));
        const UnitStack& stack = state.fleets[sea];
        if (stack.count() == 0) gains.push_back(1.0);
        else if (biggest + 2U > stack.count()) gains.push_back(0.7 * (1.0 + w.denial));
    }
    std::ranges::sort(gains, std::greater<>());
    double value = 0;
    for (std::size_t i = 0; i < gains.size() && i < 3; ++i) value += gains[i];
    return value * w.income;
}

/// Arès : les îles qu'on peut prendre dans le tour (2 au plus), par une chaîne de nos flottes, si nos
/// troupes de départ (+3 recrues) dépassent nettement la défense (troupes et forteresses).
double land_grab(const Board& board, const State& state, PlayerId me, const Weights& w) {
    std::array<double, kMaxIslands> best{};
    for (const IslandId from : board.island_ids) {
        const UnitStack& army = state.troops[from];
        if (state.island_owner[from] != me || army.owner() != me || army.count() == 0) continue;
        const unsigned attackers = army.count() + 3U;
        const std::uint16_t targets = reachable_islands(board, state, me, from);
        for (const IslandId target : board.island_ids) {
            if (((targets >> target) & 1U) == 0 || state.island_owner[target] == me) continue;
            unsigned defense = state.troops[target].owner() != me ? state.troops[target].count() : 0U;
            for (std::size_t slot = 0; slot < board.islands[target].size; ++slot) {
                const Building built = state.buildings[target][slot];
                defense += built == Building::fortress || built == Building::metropolis ? 1U : 0U;
            }
            if (attackers < defense + 2U) continue;
            const double horns = board.islands[target].horns + state.extra_prosperity[target];
            double gain = w.island + horns * w.income;
            if (state.island_owner[target] != 0) gain *= 1.0 + w.denial;
            best[target] = std::max(best[target], gain);
        }
    }
    std::ranges::sort(best, std::greater<>());
    return best[0] + best[1];
}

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
            // Pas d'action : ni conquête, ni construction, ni recrutement. À 2 joueurs, chacun a deux pions
            // et chaque pion Apollon rapporte : Apollon y reste bon ; à 5 joueurs aussi, la pénalité fait perdre
            // (mesuré en arène, voir docs/bots.md).
            if (state.player_count == 3 || state.player_count == 4) value -= w.apollo_tempo;
            break;
        case God::poseidon: {
            unsigned fleets = 0;
            for (const UnitStack& stack : state.fleets) fleets += stack.owner() == me ? stack.count() : 0U;
            value += w.fleet * std::min(3U, 8U > fleets ? 8U - fleets : 0U) * 0.7;
            if (state.player_count >= 3) value += w.grab * sea_grab(board, state, me, w);
            value *= 1.0 + w.early * earliness(state);
            value /= 1.0 + w.rich * static_cast<double>(income_now > 5U ? income_now - 5U : 0U);
            break;
        }
        case God::ares: {
            unsigned troops = 0;
            for (const UnitStack& stack : state.troops) troops += stack.owner() == me ? stack.count() : 0U;
            value += w.troop * std::min(3U, 8U > troops ? 8U - troops : 0U) * 0.9;
            if (state.player_count >= 3) value += w.grab * land_grab(board, state, me, w);
            value *= 1.0 + w.early * earliness(state);
            break;
        }
        case God::zeus: {
            value += w.priest;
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
