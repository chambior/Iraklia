// Client-side board model (mirrors server/src/iraklia/board.py; format: docs/board.md).
#pragma once
#include <nlohmann/json.hpp>

#include "i18n.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace iraklia {

struct Hex {
    int x = 0, y = 0;
    bool operator==(const Hex&) const = default;
    auto operator<=>(const Hex&) const = default;
};

struct Tile {
    Hex pos;
    bool land = false;
    int island = 0;  // land only
    bool horn = false;  // sea only
};

struct Island {
    int id = 0;
    std::vector<Hex> tiles;
    int horns = 0;
    int owner = 0;
};

struct Fleet { int player; Hex pos; };
struct Army { int player; int island; };

struct Board {
    int players = 0;
    std::vector<Tile> tiles;
    std::map<int, Island> islands;
    std::vector<Fleet> fleets;
    std::vector<Army> armies;

    const Tile* tile_at(Hex h) const {
        auto it = std::find_if(tiles.begin(), tiles.end(), [&](const Tile& t) { return t.pos == h; });
        return it == tiles.end() ? nullptr : &*it;
    }
};

// Remembers a board's islands, to know when what is computed from them must be redone. It compares the islands
// themselves: the next game's board may take the same place in memory and have as many hexes (2 and 3 players).
class IslandShapes {
public:
    // True if the islands of `board` are not the remembered ones; they then replace them.
    bool update(const Board& board) {
        if (std::ranges::equal(known_, board.islands, [](const auto& a, const auto& b) { return a.first == b.first && a.second == b.second.tiles; }))
            return false;
        known_.clear();
        for (const auto& [id, isl] : board.islands) known_.emplace(id, isl.tiles);
        return true;
    }

private:
    std::map<int, std::vector<Hex>> known_;
};

// Throws std::runtime_error if the map is malformed.
inline Board board_from_json(const nlohmann::json& j) {
    try {
        if (j.at("version").get<int>() != 1) throw std::runtime_error(i18n::tr("version de carte non supportée"));
        Board b;
        b.players = j.at("players").get<int>();
        for (const auto& t : j.at("tiles")) {
            Tile tile;
            tile.pos = {t.at("x").get<int>(), t.at("y").get<int>()};
            const auto kind = t.at("kind").get<std::string>();
            if (kind == "land") { tile.land = true; tile.island = t.at("island").get<int>(); }
            else if (kind == "sea") { tile.horn = t.value("horn", false); }
            else throw std::runtime_error(i18n::trf("type de case inconnu : {}", {kind}));
            b.tiles.push_back(tile);
        }
        for (const auto& i : j.at("islands")) {
            Island isl{i.at("id").get<int>(), {}, i.at("horns").get<int>(), i.at("owner").get<int>()};
            for (const auto& c : i.at("tiles")) isl.tiles.push_back({c.at(0).get<int>(), c.at(1).get<int>()});
            b.islands[isl.id] = std::move(isl);
        }
        for (const auto& f : j.at("fleets"))
            b.fleets.push_back({f.at("player").get<int>(), {f.at("x").get<int>(), f.at("y").get<int>()}});
        for (const auto& a : j.at("armies"))
            b.armies.push_back({a.at("player").get<int>(), a.at("island").get<int>()});
        return b;
    } catch (const nlohmann::json::exception& e) {
        throw std::runtime_error(i18n::trf("carte mal formée : {}", {e.what()}));
    }
}

}  // namespace iraklia
