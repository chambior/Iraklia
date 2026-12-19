// Movement helpers (mirrors server/src/iraklia/pathfinding.py): the client shows the player
// where their fleets and armies can go, and builds the path itself. The server remains
// the referee: it re-checks everything.
#pragma once
#include "board.hpp"

#include <deque>
#include <map>
#include <set>
#include <vector>

namespace iraklia {

using Path = std::vector<Hex>;  // start excluded, end included

// Sea hexes reachable in at most `max_steps` steps, with a shortest path for each.
// An enemy fleet stops movement (it can be entered, not passed through); `blocked` (the
// Kraken) is impassable.
inline std::map<Hex, Path> reachable_in(const Board& board, Hex start, int max_steps,
                                        const std::set<Hex>& enemy_fleets = {},
                                        const std::set<Hex>& blocked = {}) {
    static constexpr int kDx[6] = {1, -1, 0, 0, 1, -1}, kDy[6] = {0, 0, 1, -1, 1, -1};
    std::map<Hex, Path> paths;
    const auto* t0 = board.tile_at(start);
    if (!t0 || t0->land) return paths;
    paths[start] = {};
    std::deque<Hex> queue{start};
    while (!queue.empty()) {
        const Hex cur = queue.front();
        queue.pop_front();
        const auto& path = paths[cur];
        if (static_cast<int>(path.size()) >= max_steps || (cur != start && enemy_fleets.count(cur))) continue;
        for (int i = 0; i < 6; ++i) {
            const Hex n{cur.x + kDx[i], cur.y + kDy[i]};
            const auto* t = board.tile_at(n);
            if (!t || t->land || blocked.count(n) || paths.count(n)) continue;
            Path next = path;
            next.push_back(n);
            paths[n] = std::move(next);
            queue.push_back(n);
        }
    }
    paths.erase(start);
    return paths;
}

// Sea hexes next to the islands `islands` (a Polyphemus shore: no landing there and, unless the
// variant is on, no passing through).
inline std::set<Hex> sea_shore(const Board& board, const std::set<int>& islands) {
    static constexpr int kDx[6] = {1, -1, 0, 0, 1, -1}, kDy[6] = {0, 0, 1, -1, 1, -1};
    std::set<Hex> shore;
    for (const int id : islands) {
        const auto isl = board.islands.find(id);
        if (isl == board.islands.end()) continue;
        for (const Hex& tile : isl->second.tiles)
            for (int i = 0; i < 6; ++i) {
                const Hex n{tile.x + kDx[i], tile.y + kDy[i]};
                const auto* t = board.tile_at(n);
                if (t && !t->land) shore.insert(n);
            }
    }
    return shore;
}

// Islands reachable by an army from `from_island` via a chain of the player's fleets.
inline std::set<int> army_destinations(const Board& board, const std::set<Hex>& own_fleets, int from_island) {
    static constexpr int kDx[6] = {1, -1, 0, 0, 1, -1}, kDy[6] = {0, 0, 1, -1, 1, -1};
    std::set<int> reachable;
    const auto isl = board.islands.find(from_island);
    if (isl == board.islands.end()) return reachable;
    std::set<Hex> fleets;
    for (const auto& f : own_fleets) {
        const auto* t = board.tile_at(f);
        if (t && !t->land) fleets.insert(f);
    }
    std::deque<Hex> chain;
    std::set<Hex> seen;
    for (const auto& f : fleets)
        for (int i = 0; i < 6; ++i) {
            const Hex n{f.x + kDx[i], f.y + kDy[i]};
            const auto* t = board.tile_at(n);
            if (t && t->land && t->island == from_island && !seen.count(f)) { seen.insert(f); chain.push_back(f); }
        }
    while (!chain.empty()) {
        const Hex cur = chain.front();
        chain.pop_front();
        for (int i = 0; i < 6; ++i) {
            const Hex n{cur.x + kDx[i], cur.y + kDy[i]};
            const auto* t = board.tile_at(n);
            if (t && t->land) reachable.insert(t->island);
            else if (fleets.count(n) && !seen.count(n)) { seen.insert(n); chain.push_back(n); }
        }
    }
    reachable.erase(from_island);
    return reachable;
}

}  // namespace iraklia
