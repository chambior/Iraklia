// Attacking the last island: end-of-game certificate (docs/derniere-ile.md §4 and §5).
//
// The proof is conservative: each approximation adds threats (never a false positive). It is
// computed in the post-conquest state, once and for all: Acc and Take are fixed sets, and the
// search only tracks the owners of the Metropolises.

#include "iraklia/last_island.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <memory>
#include <optional>
#include <unordered_set>

#include "iraklia/engine.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/queries.hpp"
#include "iraklia/rng.hpp"
#include "iraklia/sink.hpp"

namespace iraklia {

namespace {

constexpr std::array<Building, 4> kBasic{Building::port, Building::fortress, Building::temple, Building::university};
constexpr unsigned kFleetRecruits = 4;    // max fleets recruited per Poseidon turn

constexpr std::uint32_t kAllCreatures = (1U << kCreatureCount) - 1U;
constexpr std::uint32_t kFigurineCreatures = creature_bit(Creature::minotaur) | creature_bit(Creature::medusa) |
                                             creature_bit(Creature::chiron) | creature_bit(Creature::polyphemus);
// Creatures that give a player on Ares every island, in version 1 (§5.3)
constexpr std::uint32_t kSeaMovers =
    creature_bit(Creature::siren) | creature_bit(Creature::sylph) | creature_bit(Creature::polyphemus);

std::uint16_t island_bit(IslandId island) { return static_cast<std::uint16_t>(1U << island); }

std::uint16_t islands_of(const Board& board, const State& state, PlayerId player) {
    std::uint16_t mask = 0;
    for (const IslandId island : board.island_ids) {
        if (state.island_owner[island] == player) mask = static_cast<std::uint16_t>(mask | island_bit(island));
    }
    return mask;
}

bool has_metropolis(const State& state, IslandId island) {
    return std::ranges::find(state.buildings[island], Building::metropolis) != state.buildings[island].end();
}

bool has_all_types(const Board& board, const State& state, PlayerId player) {
    std::array<bool, 4> found{};
    for (const IslandId island : board.island_ids) {
        if (state.island_owner[island] != player) continue;
        for (std::size_t kind = 0; kind < kBasic.size(); ++kind) {
            if (std::ranges::find(state.buildings[island], kBasic[kind]) != state.buildings[island].end()) found[kind] = true;
        }
    }
    return std::ranges::all_of(found, [](bool f) { return f; });
}

/// `player`'s islands without a Metropolis: where the Metropolis owed can be placed.
std::uint16_t free_islands(const Board& board, const State& state, PlayerId player) {
    std::uint16_t mask = 0;
    for (const IslandId island : board.island_ids) {
        if (state.island_owner[island] == player && !has_metropolis(state, island)) {
            mask = static_cast<std::uint16_t>(mask | island_bit(island));
        }
    }
    return mask;
}

unsigned units(const std::array<UnitStack, kMaxSea>& stacks, PlayerId player) {
    unsigned total = 0;
    for (const UnitStack& stack : stacks) {
        if (!stack.empty() && stack.owner() == player) total += stack.count();
    }
    return total;
}

bool has_troops(const State& state, PlayerId player) {
    return std::ranges::any_of(state.troops, [&](const UnitStack& s) { return !s.empty() && s.owner() == player; });
}

/// Ares closure (§5.3): the islands of `start` and all those reached through a connected component
/// of `fleets` that borders an island already reached.
std::uint16_t ares_closure(const Board& board, std::uint64_t fleets, std::uint16_t start) {
    // connected components of the fleet hexes, and the islands each one borders
    std::vector<std::uint16_t> shores;
    std::uint64_t left = fleets;
    while (left != 0) {
        std::uint64_t component = left & (~left + 1);
        std::uint64_t frontier = component;
        while (frontier != 0) {
            const auto cell = static_cast<std::size_t>(std::countr_zero(frontier));
            frontier &= frontier - 1;
            const std::uint64_t grow = board.sea_near[cell] & fleets & ~component;
            component |= grow;
            frontier |= grow;
        }
        left &= ~component;
        std::uint16_t shore = 0;
        for (std::uint64_t bits = component; bits != 0; bits &= bits - 1) {
            shore = static_cast<std::uint16_t>(shore | board.sea_islands[static_cast<std::size_t>(std::countr_zero(bits))]);
        }
        shores.push_back(shore);
    }
    std::uint16_t reached = start;
    for (bool grew = true; grew;) {
        grew = false;
        for (const std::uint16_t shore : shores) {
            if ((shore & reached) != 0 && (shore & ~reached) != 0) {
                reached = static_cast<std::uint16_t>(reached | shore);
                grew = true;
            }
        }
    }
    return reached;
}

/// All hexes at most `steps` steps from a hex of `cells` (steps from neighbouring hex to neighbouring
/// hex, ignoring blockages).
std::uint64_t dilate(const Board& board, std::uint64_t cells, unsigned steps) {
    for (unsigned i = 0; i < steps; ++i) {
        std::uint64_t grown = cells;
        for (std::uint64_t bits = cells; bits != 0; bits &= bits - 1) {
            grown |= board.sea_near[static_cast<std::size_t>(std::countr_zero(bits))];
        }
        if (grown == cells) break;
        cells = grown;
    }
    return cells;
}

}  // namespace

unsigned metropolises_after_conquest(const Board& board, const State& after, PlayerId player) {
    const unsigned owned = metropolis_count(board, after, player);
    const bool due = has_all_types(board, after, player) && free_islands(board, after, player) != 0;
    return owned + (due ? 1U : 0U);
}

std::vector<RemainingTurn> remaining_threats(const Board& board, const State& after) {
    std::vector<RemainingTurn> turns;
    const std::size_t first = static_cast<std::size_t>(after.action_cursor) + 1;
    for (std::size_t i = first; i < after.action_order.size(); ++i) turns.push_back(RemainingTurn{after.action_order[i]});

    std::uint16_t all_islands = 0;
    for (const IslandId island : board.island_ids) all_islands = static_cast<std::uint16_t>(all_islands | island_bit(island));
    const auto in_play = [&](PlayerId player) { return islands_of(board, after, player) != 0; };

    std::uint32_t track = 0;
    for (const Creature creature : after.creature_track) track |= creature_bit(creature);
    const bool track_empty = track == 0;
    const bool chimera_on_track = (track & creature_bit(Creature::chimera)) != 0;
    std::uint32_t discard = 0;
    for (const Creature creature : after.creature_discard) discard |= creature_bit(creature);
    std::uint32_t board_figurines = 0;
    for (const Figurine& figurine : after.figurines) board_figurines |= creature_bit(figurine.creature);

    /// Whether the turn at index `index`, in the round's full order, is the one where the engine
    /// releases the figurines of that turn's player: true if this turn releases them.
    const auto releases = [&](std::size_t index) {
        const PlayerId player = after.action_order[index].player;
        if (!board.rules.figurines_until_first_turn) return true;  // old rules: at each of their turns
        for (std::size_t j = 0; j < index; ++j) {
            if (after.action_order[j].player == player) return false;  // not their first turn of the round
        }
        return true;
    };

    bool zeus_seen = false;
    std::uint32_t released = 0;  // board figurines back in the discard pile (§5.2.1, case 1)
    bool cancel = false;         // a board figurine can be cancelled (§5.2.1, case 2)
    for (std::size_t t = 0; t < turns.size(); ++t) {
        RemainingTurn& turn = turns[t];
        const std::size_t index = first + t;
        const PlayerId player = turn.slot.player;
        zeus_seen = zeus_seen || turn.slot.god == God::zeus;
        if (releases(index)) {
            for (const Figurine& figurine : after.figurines) {
                if (figurine.player == player) released |= creature_bit(figurine.creature);
            }
        }
        const auto access = [&] {
            if (turn.slot.god == God::apollo) return 0U;  // Apollo does not summon a creature
            if (zeus_seen && !track_empty) return kAllCreatures;
            const std::uint32_t defausse = discard | released | (cancel ? board_figurines : 0U);
            return track | (chimera_on_track ? defausse : 0U);
        };
        turn.creatures = access();
        if (!cancel && !board.rules.figurines_coexist && board_figurines != 0 && (turn.creatures & kFigurineCreatures) != 0) {
            cancel = true;  // this player can cancel a board figurine from this turn on
            turn.creatures = access();
        }

        if (!in_play(player) || turn.slot.god == God::apollo) continue;  // eliminated player, or Apollo: nothing
        const std::uint16_t own = islands_of(board, after, player);
        const bool pegasus = (turn.creatures & creature_bit(Creature::pegasus)) != 0;
        if (pegasus && (has_troops(after, player) || turn.slot.god == God::ares)) {
            turn.takes = all_islands;
            continue;
        }
        if (turn.slot.god != God::ares) continue;
        if ((turn.creatures & kSeaMovers) != 0) {
            turn.takes = all_islands;
            continue;
        }
        // Naval retreats under attacks by a Poseidon who plays earlier (§5.3.1)
        std::uint64_t fleets = fleet_mask(board, after, player);
        const unsigned ships = units(after.fleets, player);
        unsigned budget = 0;
        for (std::size_t s = 0; s < t; ++s) {
            const ActionSlot other = turns[s].slot;
            if (other.god != God::poseidon || other.player == player) continue;
            const unsigned theirs = units(after.fleets, other.player);
            if (theirs == 0 && !in_play(other.player)) continue;  // neither fleet nor island to recruit some
            // no cap at 8: the limit applies to fleets in play at a given moment, and losses during
            // the turn free up room for the 4 recruits
            budget += theirs + kFleetRecruits - 1U;
        }
        if (budget != 0 && ships != 0) fleets = dilate(board, fleets, budget + ships - 1U);
        turn.takes = ares_closure(board, fleets, own);
    }
    return turns;
}

LastIslandCheck last_island_certificate(const Board& board, const State& after, PlayerId attacker) {
    const unsigned target = after.player_count == 2 ? 3U : 2U;
    LastIslandCheck check;

    // §4: the victory count right after the conquest
    const unsigned mine = metropolises_after_conquest(board, after, attacker);
    if (mine < target) {
        check.reason = "il faut avoir " + std::to_string(target) + " Métropoles après la conquête (tu en aurais " +
                       std::to_string(mine) + ")";
        check.code = "too_few_metropolises";
        check.args = {{"needed", static_cast<int>(target)}, {"have", static_cast<int>(mine)}};
        return check;
    }

    // The board's Metropolises and their owners; the Metropolis owed is placed further down.
    std::vector<IslandId> metros;
    for (const IslandId island : board.island_ids) {
        if (has_metropolis(after, island) && after.island_owner[island] != 0) metros.push_back(island);
    }
    const bool due = has_all_types(board, after, attacker) && free_islands(board, after, attacker) != 0;

    // §5.1: pigeonhole shortcut
    unsigned in_play = 0;
    for (PlayerId id = 1; id <= after.player_count; ++id) in_play += islands_of(board, after, id) != 0 ? 1U : 0U;
    const auto total = static_cast<unsigned>(metros.size()) + (due ? 1U : 0U);
    if (total >= in_play * (target - 1U) + 1U) {
        check.allowed = true;
        return check;
    }

    const std::vector<RemainingTurn> turns = remaining_threats(board, after);

    // §5.4: every sequence of Metropolis takes; a single one that does not end is enough to refuse.
    // The Metropolis owed: one placement that keeps the proof is enough (§7).
    std::vector<IslandId> placements;
    if (due) {
        const std::uint16_t candidates = free_islands(board, after, attacker);
        for (const IslandId island : board.island_ids) {
            if ((candidates & island_bit(island)) != 0) placements.push_back(island);
        }
    } else {
        placements.push_back(0);
    }

    std::string first_reason;
    std::string first_code;
    std::vector<std::pair<std::string, std::variant<int, std::string>>> first_args;
    for (const IslandId placed : placements) {
        std::vector<IslandId> islands = metros;
        if (placed != 0) islands.push_back(placed);
        std::vector<PlayerId> owners;
        for (const IslandId island : islands) owners.push_back(after.island_owner[island]);

        std::unordered_set<std::uint64_t> finished;  // (turn, owners) states whose every sequence ends
        std::vector<std::pair<std::size_t, IslandId>> path;  // the sequence that does not end (turn, island taken)
        const auto pack = [&](std::size_t t, const std::vector<PlayerId>& who) {
            std::uint64_t key = t;
            for (const PlayerId p : who) key = key * 8U + p;
            return key;
        };
        const auto ends = [&](auto&& self, std::size_t t, std::vector<PlayerId>& who) -> bool {
            if (t == turns.size()) {
                std::array<unsigned, kMaxPlayers + 1> count{};
                for (const PlayerId p : who) ++count[p];
                for (PlayerId id = 1; id <= after.player_count; ++id) {
                    if (count[id] >= target) return true;
                }
                return false;
            }
            const std::uint64_t key = pack(t, who);
            if (finished.contains(key)) return true;
            const PlayerId taker = turns[t].slot.player;
            std::vector<std::size_t> options;
            for (std::size_t m = 0; m < islands.size(); ++m) {
                if (who[m] != taker && (turns[t].takes & island_bit(islands[m])) != 0) options.push_back(m);
            }
            const std::size_t subsets = std::size_t{1} << options.size();
            for (std::size_t subset = 0; subset < subsets; ++subset) {
                std::vector<PlayerId> next = who;
                for (std::size_t k = 0; k < options.size(); ++k) {
                    if (((subset >> k) & 1U) != 0) next[options[k]] = taker;
                }
                if (!self(self, t + 1, next)) {
                    for (std::size_t k = options.size(); k-- > 0;) {
                        if (((subset >> k) & 1U) != 0) path.insert(path.begin(), {t, islands[options[k]]});
                    }
                    return false;
                }
            }
            finished.insert(key);
            return true;
        };
        if (ends(ends, 0, owners)) {
            check.allowed = true;
            return check;
        }
        if (first_reason.empty()) {
            std::string steps;
            for (const auto& [t, island] : path) {
                if (!steps.empty()) steps += ", puis ";
                steps += "le joueur " + std::to_string(turns[t].slot.player) + " (" +
                         std::string(to_string(turns[t].slot.god)) + ") peut prendre la Métropole de l'île " +
                         std::to_string(island);
            }
            first_reason = steps.empty() ? std::string("la partie peut continuer après ce cycle")
                                         : steps + " : la partie peut continuer après ce cycle";
            if (path.empty()) {
                first_code = "game_continues";
            } else {  // the first take of the sequence, and how many follow
                const auto& [t, island] = path.front();
                first_code = path.size() == 1 ? "metropolis_take" : "metropolis_takes";
                first_args = {{"player", static_cast<int>(turns[t].slot.player)},
                              {"god", std::string(to_string(turns[t].slot.god))},
                              {"island", static_cast<int>(island)}};
                if (path.size() > 1) first_args.emplace_back("more", static_cast<int>(path.size() - 1));
            }
        }
    }
    check.reason = first_reason;
    check.code = first_code;
    check.args = first_args;
    return check;
}

State with_empty_track(const State& state) {
    State out = state;
    for (Creature& card : out.creature_track) {
        if (card != Creature::none && !out.creature_discard.contains(card)) out.creature_discard.push_back(card);
        card = Creature::none;
    }
    return out;
}

namespace {

/// The proof holds if the track is cleared: condition to keep after each forced purchase (§6.4).
bool holds_when_cleared(const Board& board, const State& state, PlayerId attacker) {
    return last_island_certificate(board, with_empty_track(state), attacker).allowed;
}

/// Plays `action` on a copy (separate randomness): the resulting state, or nothing if the action is refused
/// or starts a battle (a forced purchase must not launch a new attack).
std::optional<State> try_action(const Board& board, const State& state, const Action& action) {
    State next = state;
    Pcg32Rng rng(0x1A57);
    NullSink sink;
    if (apply(board, next, action, rng, sink) != ErrorCode::ok) return std::nullopt;
    if (next.battle.kind != BattleKind::none) return std::nullopt;
    return next;
}

bool plan_from(const Board& board, const State& state, PlayerId attacker) {
    if (state.pending_metropolis == attacker) {  // the Metropolis owed first, with a placement that keeps the proof
        const auto list = std::make_unique<ActionList>();
        legal_actions(board, state, *list);
        for (const Action& action : *list) {
            if (!action.is<FoundMetropolis>()) continue;
            if (const auto next = try_action(board, state, action);
                next && holds_when_cleared(board, *next, attacker) && plan_from(board, *next, attacker)) {
                return true;
            }
        }
        return false;
    }
    std::vector<std::uint8_t> slots;  // the Chimera first: afterwards nothing copies the discard pile
    for (std::uint8_t slot = 0; slot < kTrackSlots; ++slot) {
        if (state.creature_track[slot] == Creature::chimera) slots.insert(slots.begin(), slot);
        else if (state.creature_track[slot] != Creature::none) slots.push_back(slot);
    }
    if (slots.empty()) return last_island_certificate(board, state, attacker).allowed;
    const auto list = std::make_unique<ActionList>();
    legal_actions(board, state, *list);
    for (const std::uint8_t slot : slots) {  // the card bought first; the others follow
        for (const Action& action : *list) {
            if (!action.is<BuyCreature>() || action.get<BuyCreature>().slot != slot) continue;
            const auto next = try_action(board, state, action);
            if (!next || !holds_when_cleared(board, *next, attacker)) continue;
            if (plan_from(board, *next, attacker)) return true;
            break;  // the first valid effect of this card; otherwise, another order
        }
    }
    return false;
}

}  // namespace

bool clear_plan_exists(const Board& board, const State& state, PlayerId attacker) {
    State start = state;
    start.pending_clear_track = 0;  // the search checks the proof itself, without the engine's locks
    start.last_island_attacker = 0;
    return plan_from(board, start, attacker);
}

LastIslandCheck last_island_verdict(const Board& board, const State& after, PlayerId attacker) {
    LastIslandCheck check = last_island_certificate(board, after, attacker);
    if (check.allowed) return check;
    if (std::ranges::all_of(after.creature_track, [](Creature c) { return c == Creature::none; })) return check;
    if (!holds_when_cleared(board, after, attacker)) return check;  // even an empty track is not enough
    if (!clear_plan_exists(board, after, attacker)) {
        check.reason = "impossible d'acheter les créatures restantes de la piste sans rouvrir la partie";
        check.code = "track_purchase_impossible";
        check.args.clear();
        return check;
    }
    check.allowed = true;
    check.clear_track = true;
    check.reason.clear();
    check.code.clear();
    check.args.clear();
    return check;
}

}  // namespace iraklia
