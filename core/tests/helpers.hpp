#pragma once

// Shared helpers for the core tests (counterparts of tests/boards.py and the pytest helpers).

#include <algorithm>
#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "iraklia/engine.hpp"
#include "iraklia/json_io.hpp"
#include "iraklia/rng.hpp"

namespace testing_helpers {

using namespace iraklia;

inline Board load_map(int players) {
    const auto file = std::filesystem::path(MAPS_DIR) / (std::to_string(players) + "p.json");
    auto board = load_board(file);
    REQUIRE(board.has_value());
    board->rules.shuffle_starts = false;  // map starts go to the seat with the same number (tests are written for that)
    return *board;
}

using Cell = std::pair<int, int>;

/// Tiny board built without a file: (sea, islands, fleets (player, x, y), players).
inline Board make_board(const std::vector<Cell>& sea,
                        const std::map<int, std::vector<Cell>>& islands,
                        const std::vector<std::array<int, 3>>& fleets = {}, int players = 2,
                        const std::vector<Cell>& horns = {}) {
    nlohmann::json tiles = nlohmann::json::array();
    for (const auto& [x, y] : sea) {
        nlohmann::json tile = {{"x", x}, {"y", y}, {"kind", "sea"}};
        if (std::ranges::find(horns, Cell{x, y}) != horns.end()) tile["horn"] = true;
        tiles.push_back(tile);
    }
    nlohmann::json island_list = nlohmann::json::array();
    for (const auto& [id, cells] : islands) {
        nlohmann::json island_tiles = nlohmann::json::array();
        for (const auto& [x, y] : cells) {
            tiles.push_back({{"x", x}, {"y", y}, {"kind", "land"}, {"island", id}});
            island_tiles.push_back({x, y});
        }
        island_list.push_back({{"id", id}, {"tiles", island_tiles}, {"horns", 0}, {"owner", 0}});
    }
    nlohmann::json fleet_list = nlohmann::json::array();
    for (const auto& [player, x, y] : fleets) fleet_list.push_back({{"player", player}, {"x", x}, {"y", y}});
    const nlohmann::json data = {{"version", 1},        {"players", players}, {"tiles", tiles},
                                 {"islands", island_list}, {"fleets", fleet_list}, {"armies", nlohmann::json::array()}};
    auto board = board_from_json(data);
    REQUIRE(board.has_value());
    return *board;
}

/// A game in progress: board, state, randomness and the event log of the last move.
struct Game {
    Board board;
    State state;
    Pcg32Rng rng;
    EventLog log;

    Game(Board b, std::uint64_t seed) : board(std::move(b)), rng(seed) {
        auto created = new_game(board, rng, log);
        REQUIRE(created.has_value());
        state = *created;
    }

    ErrorCode apply(const Action& action) {
        log.events.clear();
        return iraklia::apply(board, state, action, rng, log);
    }
    ErrorCode bid(PlayerId player, God god, std::uint8_t amount = 0) {
        return apply(Action::make(PlaceBid{player, god, amount}));
    }
    /// Player who must bid: the displaced player, otherwise the next one in turn order.
    [[nodiscard]] PlayerId bidder() const {
        return state.displaced.player != 0 ? state.displaced.player : state.turn_order[state.bid_cursor];
    }
    /// Makes the player whose turn it is bid.
    ErrorCode bid_next(God god, std::uint8_t amount = 0) { return bid(bidder(), god, amount); }

    template <class P>
    [[nodiscard]] std::optional<P> find() const {
        for (const Event& e : log.events) {
            if (e.is<P>()) return e.get<P>();
        }
        return std::nullopt;
    }
    template <class P>
    [[nodiscard]] std::size_t count() const {
        return static_cast<std::size_t>(std::ranges::count_if(log.events, [](const Event& e) { return e.is<P>(); }));
    }
};

/// Frozen-trace action that calls the Zephyr in the old format (Poseidon groups). It is read back
/// as one-hex steps, so it is not rewritten identically, and its `FleetsMoved` events are split
/// step by step: only the resulting state is compared (see docs/rules.md, Zephyr).
inline bool legacy_sylph(const nlohmann::json& action) {
    if (!action.contains("effect")) return false;
    const nlohmann::json* effect = &action.at("effect");
    if (effect->value("_", "") == "ChimeraEffect") effect = &effect->at("effect");
    if (effect->value("_", "") != "SylphEffect") return false;
    for (const nlohmann::json& move : effect->at("moves")) {
        if (move.contains("steps")) return true;
    }
    return false;
}

inline Game start(int players = 5, std::uint64_t seed = 3) { return Game(load_map(players), seed); }

inline std::vector<God> gods_of(const State& state) {
    return {state.gods_visible.begin(), state.gods_visible.end()};
}

inline void all_bid_apollo(Game& game) {
    for (std::size_t i = 0; i < game.state.turn_order.size(); ++i) {
        REQUIRE(game.bid_next(God::apollo) == ErrorCode::ok);
    }
}

template <class T>
std::vector<T> sorted(std::vector<T> items) {
    std::ranges::sort(items);
    return items;
}


/// Forced dice (faces 0 to 3), to play a battle by hand. One roll too many fails the test.
class FixedDice final : public Rng {
public:
    explicit FixedDice(std::vector<std::uint8_t> faces) : faces_(std::move(faces)) {}
    void shuffle(std::span<std::uint8_t>) override { FAIL("aucun mélange attendu"); }
    std::uint8_t die() override {
        REQUIRE(next_ < faces_.size());
        return faces_[next_++];
    }
    [[nodiscard]] bool exhausted() const { return next_ == faces_.size(); }
    [[nodiscard]] std::unique_ptr<Rng> clone() const override { return std::make_unique<FixedDice>(*this); }

private:
    std::vector<std::uint8_t> faces_;
    std::size_t next_ = 0;
};

/// Board in a line: sea (0,0)..(4,0) (indices 0 to 4), island 1 at (0,1) (next to hex 0) and
/// island 2 at (4,1) (next to hexes 3 and 4). Player 1 plays god `god`.
struct Line {
    Board board = make_board({{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}}, {{1, {{0, 1}}}, {2, {{4, 1}}}});
    State state;
    Pcg32Rng default_rng{1};
    Rng* rng = &default_rng;
    EventLog log;

    explicit Line(God god) {
        state.player_count = 2;
        state.phase = Phase::actions;
        state.action_order.push_back({1, god});
        state.action_order.push_back({2, God::apollo});
        state.players[0].gold = 10;
        state.island_owner[1] = 1;
        state.island_owner[2] = 2;
    }
    ErrorCode apply(const Action& action) {
        log.events.clear();
        return iraklia::apply(board, state, action, *rng, log);
    }
    template <class P>
    [[nodiscard]] std::optional<P> find() const {
        for (const Event& e : log.events) {
            if (e.is<P>()) return e.get<P>();
        }
        return std::nullopt;
    }
    template <class P>
    [[nodiscard]] std::size_t count() const {
        return static_cast<std::size_t>(std::ranges::count_if(log.events, [](const Event& e) { return e.is<P>(); }));
    }
};

}  // namespace testing_helpers
