#pragma once

// Aides communes aux tests du cœur (équivalents de tests/boards.py et des helpers de pytest).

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
    board->rules.shuffle_starts = false;  // départs de la carte au siège de même numéro (tests écrits pour eux)
    return *board;
}

using Cell = std::pair<int, int>;

/// Plateau minuscule sans passer par un fichier : (mer, îles, flottes (joueur, x, y), joueurs).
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

/// Une partie en cours : plateau, état, hasard et journal des événements du dernier coup.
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
    /// Joueur qui doit miser : le joueur délogé, sinon le suivant dans l'ordre du tour.
    [[nodiscard]] PlayerId bidder() const {
        return state.displaced.player != 0 ? state.displaced.player : state.turn_order[state.bid_cursor];
    }
    /// Fait miser le joueur dont c'est le tour.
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

/// Action des traces figées qui appelle le Zéphyr dans l'ancien format (groupes de Poséidon). Elle se
/// relit en pas d'une case, donc ne se réécrit pas à l'identique, et ses événements `FleetsMoved` sont
/// découpés pas à pas : on ne compare que l'état obtenu (voir docs/rules.md, Zéphyr).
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


/// Des dés imposés (faces 0 à 3), pour jouer un combat à la main. Un tirage de trop fait échouer.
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

/// Plateau en ligne : mer (0,0)..(4,0) (indices 0 à 4), île 1 en (0,1) (voisine de la case 0) et
/// île 2 en (4,1) (voisine des cases 3 et 4). Le joueur 1 joue le dieu `god`.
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
