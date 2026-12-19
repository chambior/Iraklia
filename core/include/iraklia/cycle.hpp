#pragma once

// Building blocks of a round: income, creature track, god order, offering costs.
// Port of `cycle.py` and of the cost functions of `engine.py`.

#include <cstdint>
#include <span>

#include "iraklia/board.hpp"
#include "iraklia/rng.hpp"
#include "iraklia/small_vec.hpp"
#include "iraklia/state.hpp"

namespace iraklia {

/// A player's income: prosperity of their islands + sea trade hexes holding a fleet.
[[nodiscard]] std::uint16_t income(const Board& board, const State& state, PlayerId player);

/// Updates the track at the start of round `state.cycle` (already incremented, so >= 1): discards
/// the cheapest card if it went unused, shifts the others to the right, refills from the draw pile
/// (reshuffled with the discard pile when empty), from the cheapest slot to the dearest if
/// `cheapest_first` (`Rules::refill_cheapest_first`, 1.0.8), otherwise from the 4-gold slot.
void refresh_creatures(State& state, Rng& rng, bool cheapest_first);

struct GodArrangement {
    SmallVec<God, 4> visible;  // in track order
    SmallVec<God, 4> hidden;   // face down
};

[[nodiscard]] GodArrangement arrange_gods(std::uint16_t cycle, std::uint8_t players,
                                          const SmallVec<God, 4>& previous_visible,
                                          const SmallVec<God, 4>& previous_hidden, Rng& rng);

/// Gold actually paid for an offering: -1 per Priest, but never less than 1.
[[nodiscard]] std::uint16_t offering_cost(const PlayerState& player, std::uint16_t amount);

/// Total cost of a player's offerings (Apollo excluded). Priests save on the whole total, without
/// going below 1 gold per offering (with 2 players, each player makes two).
[[nodiscard]] std::uint16_t offerings_cost(const PlayerState& player,
                                           std::span<const std::uint8_t> amounts);

}  // namespace iraklia
