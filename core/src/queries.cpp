#include "iraklia/queries.hpp"

#include <algorithm>
#include <bit>

namespace iraklia {

std::uint8_t owned_island_count(const Board& board, const State& state, PlayerId player) {
    return static_cast<std::uint8_t>(std::ranges::count_if(
        board.island_ids, [&](IslandId id) { return state.island_owner[id] == player; }));
}

std::uint8_t metropolis_count(const Board& board, const State& state, PlayerId player) {
    int total = 0;
    for (const IslandId id : board.island_ids) {
        if (state.island_owner[id] != player) continue;
        total += static_cast<int>(std::ranges::count(state.buildings[id], Building::metropolis));
    }
    return static_cast<std::uint8_t>(total);
}

std::uint8_t creature_cost(const Board& board, const State& state, PlayerId player, std::uint8_t slot) {
    // une Métropole cumule les effets : elle compte aussi comme un Temple
    unsigned owned = 0;
    for (const IslandId island : board.island_ids) {
        if (state.island_owner[island] != player) continue;
        owned += static_cast<unsigned>(std::ranges::count(state.buildings[island], Building::temple) +
                                       std::ranges::count(state.buildings[island], Building::metropolis));
    }
    const unsigned used = board.rules.temple_once_per_cycle ? state.player(player).temples_used : state.turn.temple_discount_used;
    const unsigned left = owned > used ? owned - used : 0U;
    const unsigned base = kSlotCosts[slot];
    return static_cast<std::uint8_t>(std::max(1U, base > left ? base - left : 0U));
}

std::uint64_t fleet_mask(const Board& board, const State& state, PlayerId player) {
    std::uint64_t mask = 0;
    for (std::size_t cell = 0; cell < board.sea.size(); ++cell) {
        if (state.fleets[cell].owner() == player) mask |= std::uint64_t{1} << cell;
    }
    return mask;
}

std::uint16_t reachable_islands(const Board& board, const State& state, PlayerId player, IslandId from) {
    const std::uint64_t own = fleet_mask(board, state, player);
    std::uint64_t seen = own & board.island_shore[from];
    std::uint64_t frontier = seen;
    while (frontier != 0) {
        const auto cell = static_cast<std::size_t>(std::countr_zero(frontier));
        frontier &= frontier - 1;
        const std::uint64_t grow = board.sea_near[cell] & own & ~seen;
        seen |= grow;
        frontier |= grow;
    }
    std::uint16_t islands = 0;
    for (std::uint64_t bits = seen; bits != 0; bits &= bits - 1) {
        islands = static_cast<std::uint16_t>(islands | board.sea_islands[static_cast<std::size_t>(std::countr_zero(bits))]);
    }
    return static_cast<std::uint16_t>(islands & ~(1U << from));
}

const Figurine* figurine_on(const State& state, Creature creature, IslandId island) {
    for (const Figurine& figurine : state.figurines) {
        if (figurine.creature == creature && figurine.island == island) return &figurine;
    }
    return nullptr;
}

std::uint8_t minotaur_units(const State& state, IslandId island, PlayerId player) {
    const Figurine* minotaur = figurine_on(state, Creature::minotaur, island);
    return minotaur != nullptr && minotaur->player == player ? std::uint8_t{2} : std::uint8_t{0};
}

std::uint64_t polyphemus_shore(const Board& board, const State& state) {
    std::uint64_t shore = 0;
    for (const Figurine& figurine : state.figurines) {
        if (figurine.creature == Creature::polyphemus) shore |= board.island_shore[figurine.island];
    }
    return shore;
}

std::uint64_t forbidden_seas(const Board& board, const State& state) {
    std::uint64_t cells = polyphemus_shore(board, state);
    if (state.kraken != kNoSea) cells |= std::uint64_t{1} << state.kraken;
    return cells;
}

}  // namespace iraklia
