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

}  // namespace iraklia
