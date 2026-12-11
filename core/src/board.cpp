#include "iraklia/board.hpp"

#include <algorithm>

namespace iraklia {

std::optional<SeaIndex> Board::sea_index(Hex hex) const noexcept {
    const auto it = std::lower_bound(sea.begin(), sea.end(), hex);
    if (it == sea.end() || *it != hex) return std::nullopt;
    return static_cast<SeaIndex>(it - sea.begin());
}

IslandId Board::island_at(Hex hex) const noexcept {
    const auto it = std::lower_bound(land.begin(), land.end(), hex,
                                     [](const auto& entry, Hex h) { return entry.first < h; });
    return (it == land.end() || it->first != hex) ? IslandId{0} : it->second;
}

void Board::build_masks() {
    sea_near.fill(0);
    sea_islands.fill(0);
    island_shore.fill(0);
    for (auto& row : sea_adj) row.fill(kNoSea);
    for (std::size_t cell = 0; cell < sea.size(); ++cell) {
        const auto around = sea[cell].neighbors();
        for (std::size_t i = 0; i < around.size(); ++i) {
            const Hex& n = around[i];
            if (const auto other = sea_index(n)) {
                sea_adj[cell][i] = *other;
                sea_near[cell] |= std::uint64_t{1} << *other;
            } else if (const IslandId island = island_at(n); island != 0) {
                sea_islands[cell] = static_cast<std::uint16_t>(sea_islands[cell] | (1U << island));
                island_shore[island] |= std::uint64_t{1} << cell;
            }
        }
    }
}

}  // namespace iraklia
