#pragma once

// Offerings: what a god is worth to a player, and the bid that follows from it.
//
// A god is worth what it allows this round: a Metropolis (4 building types, or 4 Philosophers),
// a missing building, recruits, a key creature within reach (Zeus), Apollo's income; plus what
// it allows the opponents (we deny it to them: `denial`). The relative weight of the gods
// shifts over the game: Poseidon and Ares early, Zeus and Athena late, Poseidon less at high income.

#include "iraklia/action.hpp"
#include "iraklia/board.hpp"
#include "iraklia/bots/evaluation.hpp"
#include "iraklia/state.hpp"

namespace iraklia::bots {

/// How many Metropolises the player can get in one turn with this god (0, 1 or 2), with the gold
/// they have: missing building that completes the 4 types, 4th Philosopher (Athena).
[[nodiscard]] unsigned metropolises_with(const Board& board, const State& state, PlayerId player, God god);

/// Value of the god for `me`, in evaluation units (threat to opponents included).
[[nodiscard]] double god_value(const Board& board, const State& state, PlayerId me, God god, const Weights& weights);

/// Score of a bid: chance of keeping the god × its value − the gold paid.
[[nodiscard]] double bid_score(const Board& board, const State& state, const PlaceBid& bid, const Weights& weights);

}  // namespace iraklia::bots
