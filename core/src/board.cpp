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

}  // namespace iraklia
