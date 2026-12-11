#include "iraklia/queries.hpp"

#include <algorithm>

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

}  // namespace iraklia
