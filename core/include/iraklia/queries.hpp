#pragma once

// Simple questions about a state (pure functions). Port of `queries.py`.

#include <array>
#include <cstdint>

#include "iraklia/board.hpp"
#include "iraklia/state.hpp"

namespace iraklia {

[[nodiscard]] std::uint8_t owned_island_count(const Board& board, const State& state, PlayerId player);
[[nodiscard]] std::uint8_t metropolis_count(const Board& board, const State& state, PlayerId player);


/// Islands an army from `from` can reach through a chain of `player`'s fleets: a fleet next to the
/// island starts the chain, neighbouring fleets extend it, and any island next to a fleet of the
/// chain is reachable (mask: bit = island id, `from` excluded).
[[nodiscard]] std::uint16_t reachable_islands(const Board& board, const State& state, PlayerId player,
                                              IslandId from);

/// The figurine of `creature` standing on `island`, or nothing.
[[nodiscard]] const Figurine* figurine_on(const State& state, Creature creature, IslandId island);

/// The Minotaur counts as 2 troops for its owner, on the island where it stands.
[[nodiscard]] std::uint8_t minotaur_units(const State& state, IslandId island, PlayerId player);

/// Sea hexes next to an island inhabited by Polyphemus: no fleet can land there.
[[nodiscard]] std::uint64_t polyphemus_shore(const Board& board, const State& state);

/// Hexes where no fleet can stop: the Kraken, and the shore of a Polyphemus.
[[nodiscard]] std::uint64_t forbidden_seas(const Board& board, const State& state);

/// Prices of the creature track slots before discounts (4, 3 and 2 gold).
inline constexpr std::array<std::uint8_t, kTrackSlots> kSlotCosts{4, 3, 2};

/// Price of track slot `slot` for `player`, after the Temple discounts still available this turn
/// (at least 1 gold).
[[nodiscard]] std::uint8_t creature_cost(const Board& board, const State& state, PlayerId player, std::uint8_t slot);

/// Mask of the sea hexes where `player` has fleets.
[[nodiscard]] std::uint64_t fleet_mask(const Board& board, const State& state, PlayerId player);

}  // namespace iraklia
