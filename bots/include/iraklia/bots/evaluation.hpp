#pragma once

// Position evaluation: one score per player, hand-written (weights to be tuned by self-play
// later). Used by the bots that look one or more moves ahead.

#include <array>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

#include "iraklia/board.hpp"
#include "iraklia/state.hpp"

namespace iraklia::bots {

/// Value of a win: well above anything the economy can yield.
inline constexpr double kWinScore = 1000.0;

/// The evaluation weights. Each field is a number of points per unit (except `gold_cap`,
/// a gold cap). They are tuned by self-play (`iraklia-tune`); `metropolis` is the unit.
struct Weights {
    double metropolis = 100.0;
    double building_type = 6.0;  // each of the 4 building types owned (4 = a Metropolis)
    double building = 3.0;
    double philosopher = 5.0;  // the 4th becomes a Metropolis
    double island = 4.0;
    double income = 5.0;  // per gold of income
    double gold = 1.0;
    double gold_cap = 14.0;  // beyond this, gold is worth almost nothing
    double troop = 2.0;
    double fleet = 1.5;
    double priest = 2.0;

    // Offerings (see offerings.hpp). `smart_bids` = 0 restores the old bids (fixed value per god).
    double smart_bids = 1.0;
    double bid_cost = 1.0;       // cost of one gold bid, in units of `gold`
    double hold_base = 0.4;      // chance of keeping a god after a zero bid...
    double hold_slope = 0.06;    // ... plus this per gold bid
    double denial = 0.5;         // share of an opponent's threat counted when denying them a god
    double creature_pull = 10.0; // Zeus: a key creature on the track, within our gold's reach
    double early = 0.5;          // Poseidon and Ares are worth more early in the game
    double late = 0.5;           // Zeus and Athena are worth more late in the game
    double rich = 0.05;          // Poseidon is worth less at high income

    static constexpr std::size_t kCount = 20;
    /// The fields, in `kNames` order.
    static constexpr std::array<double Weights::*, kCount> kFields{
        &Weights::metropolis, &Weights::building_type, &Weights::building, &Weights::philosopher,
        &Weights::island,     &Weights::income,        &Weights::gold,     &Weights::gold_cap,
        &Weights::troop,      &Weights::fleet,         &Weights::priest,
        &Weights::smart_bids, &Weights::bid_cost,      &Weights::hold_base, &Weights::hold_slope,
        &Weights::denial,     &Weights::creature_pull, &Weights::early,     &Weights::late,
        &Weights::rich};
    static constexpr std::array<std::string_view, kCount> kNames{
        "metropolis", "building_type", "building", "philosopher", "island", "income",
        "gold",       "gold_cap",      "troop",    "fleet",       "priest",
        "smart_bids", "bid_cost",      "hold_base", "hold_slope",  "denial",
        "creature_pull", "early",      "late",     "rich"};

    [[nodiscard]] double& at(std::size_t index) { return this->*kFields[index]; }
    [[nodiscard]] double at(std::size_t index) const { return this->*kFields[index]; }
};

[[nodiscard]] std::expected<Weights, std::string> load_weights(const std::filesystem::path& file);
[[nodiscard]] std::expected<void, std::string> save_weights(const std::filesystem::path& file,
                                                            const Weights& weights);

struct Evaluation {
    std::array<double, kMaxPlayers> score{};  // indexed by player - 1
};

/// Each player's score: Metropolises, progress towards the next one (building types,
/// Philosophers), islands, income, gold, armies. Finished game: winners are worth `kWinScore`.
[[nodiscard]] Evaluation evaluate(const Board& board, const State& state, const Weights& weights = {});

/// The advantage of `me`: its score minus the mean of the others'.
[[nodiscard]] double advantage(const Evaluation& evaluation, PlayerId me, unsigned players);

}  // namespace iraklia::bots
