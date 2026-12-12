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

/// Les Métropoles qu'un joueur obtient avec deux dieux dans le même cycle (à 2 joueurs, chacun a deux
/// pions) : les bâtiments qui manquent, et le 4e Philosophe. `cost` : les PO à dépenser hors offrandes.
unsigned metropolises_with_pair(const Board& board, const State& state, PlayerId player, God a, God b, unsigned& cost) {
    const PlayerState& who = state.player(player);
    const unsigned owned = owned_types(board, state, player);
    unsigned added = 0;
    cost = 0;
    for (const God god : {a, b}) {
        const Building type = building_of(god);
        if (type != Building::none && (owned & bit_of(type)) == 0 && (added & bit_of(type)) == 0) {
            added |= bit_of(type);
            cost += 2;
        }
    }
    unsigned count = 0;
    if (added != 0 && (owned | added) == kAllTypes) ++count;
    if (a == God::athena || b == God::athena) {
        if (who.philosophers + 1U >= 4U) {
            ++count;
        } else if (who.philosophers + 2U >= 4U) {
            ++count;
            cost += 4;
        }
    }
    return cost <= who.gold ? count : 0U;
}

/// La menace d'un adversaire sur ce dieu : les Métropoles qu'il obtient s'il l'a (seul, ou avec un
/// second dieu à 2 joueurs), si elles le font gagner, et les PO qu'il doit garder en plus de la mise
/// sur ce dieu pour y arriver.
struct Threat {
    unsigned gained = 0;
    bool wins = false;
    unsigned extra = 0;
};

Threat threat_on(const Board& board, const State& state, PlayerId other, God god, bool pairs) {
    Threat best;
    const unsigned target = metropolises_to_win(state);
    const unsigned have = metropolis_count(board, state, other);
    const auto consider = [&](unsigned gained, unsigned extra) {
        if (gained == 0) return;
        const bool wins = have + gained >= target;
        if (wins > best.wins || (wins == best.wins && gained > best.gained) ||
            (wins == best.wins && gained == best.gained && extra < best.extra)) {
            best = {gained, wins, extra};
        }
    };
    const unsigned single = metropolises_with(board, state, other, god);
    consider(single, building_of(god) != Building::none ? 2U : 0U);
    if (pairs && state.player_count == 2 && god != God::apollo) {
        for (const God second : kMainGods) {
            if (second == god) continue;
            unsigned cost = 0;
            const unsigned gained = metropolises_with_pair(board, state, other, god, second, cost);
            consider(gained, cost + 1U);  // + au moins 1 PO d'offrande sur le second dieu
        }
    }
    return best;
}

/// L'adversaire peut-il encore nous déloger de ce dieu et jouer son coup ?
bool can_outbid(const State& state, PlayerId other, std::uint8_t amount, unsigned extra) {
    const PlayerState& who = state.player(other);
    return who.gold >= offering_cost(who, static_cast<std::uint16_t>(amount + 1U)) + extra;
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
        if (w.type_progress > 0.5) {
            // Un type de plus ne vaut que par la Métropole qu'il rapproche : peu au début, tout au 4e. Le
            // bâtiment compte en plus pour son pouvoir, sauf l'Université qui n'en a pas.
            const double progress = static_cast<double>(std::popcount(owned) + 1) / 4.0;
            value += w.building_type * progress + (type == Building::university ? 0.0 : w.building);
        } else {
            value += w.building_type + w.building;  // un type de plus vers les 4
        }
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
        const Threat threat = threat_on(board, state, other, god, w.blocking > 0.5);
        if (threat.gained == 0) continue;
        value += w.denial * threat.gained * w.metropolis * (threat.wins ? 4.0 : 1.0);
    }
    return value;
}

double bid_score(const Board& board, const State& state, const PlaceBid& bid, const Weights& w) {
    const PlayerId me = bid.player;
    // Se surenchérir avec un pion libre donne le même résultat qu'une mise directe ailleurs, en plus
    // cher. Seul un pion délogé y gagne : l'autre pion, délogé à son tour, peut revenir sur le dieu.
    if (w.blocking > 0.5 && bid.god != God::apollo && state.bids[static_cast<std::size_t>(bid.god)].player == me &&
        state.displaced.player != me) {
        return -1e9;
    }
    // La valeur du dieu avec l'or qui reste après la mise : on garde de quoi jouer le coup décisif.
    const auto paid = static_cast<std::uint16_t>(bid.god == God::apollo ? 0U : offering_cost(state.player(me), bid.amount));
    State after = state;
    if (w.reserve > 0.5) after.player(me).gold = static_cast<std::uint16_t>(after.player(me).gold > paid ? after.player(me).gold - paid : 0U);
    const double value = god_value(board, after, me, bid.god, w);
    if (bid.god == God::apollo) return value;  // gratuit, partagé : on le garde
    double hold = std::clamp(w.hold_base + w.hold_slope * bid.amount, 0.0, 1.0);
    // Un adversaire gagne avec ce dieu : la mise ne compte que s'il ne peut plus nous déloger.
    for (PlayerId other = 1; other <= state.player_count; ++other) {
        if (other == me) continue;
        const Threat threat = threat_on(board, state, other, bid.god, true);
        if (w.blocking > 0.5 && threat.wins && can_outbid(state, other, bid.amount, threat.extra)) hold = std::min(hold, 0.3);
    }
    return hold * value - w.bid_cost * w.gold * paid;
}

}  // namespace iraklia::bots
