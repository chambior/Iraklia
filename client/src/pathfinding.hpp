// Aides au déplacement (miroir de server/src/iraklia/pathfinding.py) : le client montre au joueur
// où ses flottes et ses armées peuvent aller, et construit le chemin lui-même. Le serveur reste
// l'arbitre : il revérifie tout.
#pragma once
#include "board.hpp"

#include <deque>
#include <map>
#include <set>
#include <vector>

namespace iraklia {

using Path = std::vector<Hex>;  // départ exclu, arrivée incluse

// Cases de mer atteignables en `max_steps` pas au plus, avec un plus court chemin pour chacune.
// Une flotte ennemie arrête le mouvement (on peut y entrer, pas la traverser) ; `blocked` (le
// Kraken) est infranchissable.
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

// Cases de mer voisines des îles `islands` (rivage d'un Polyphème : on n'y accoste pas et, sauf
// variante, on ne le traverse pas).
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

// Îles atteignables par une armée de `from_island` via une chaîne de flottes du joueur.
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
