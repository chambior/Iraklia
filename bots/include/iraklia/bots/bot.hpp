#pragma once

// A bot picks an action among the legal moves when it is its turn. It may keep memory from one
// call to the next (one game = one bot per seat).

#include <memory>
#include <span>
#include <string_view>

#include "iraklia/action.hpp"
#include "iraklia/board.hpp"
#include "iraklia/bots/evaluation.hpp"
#include "iraklia/rng.hpp"
#include "iraklia/state.hpp"

namespace iraklia::bots {

class Bot {
public:
    virtual ~Bot() = default;

    /// The action to play. `state.phase` is not `finished` and it is `current_player(state)`'s turn.
    [[nodiscard]] virtual Action choose(const Board& board, const State& state, Pcg32Rng& rng) = 0;
    [[nodiscard]] virtual std::string_view name() const noexcept = 0;
};

/// `random`: a random legal move (it rarely ends its turn before having played).
/// `heuristic`: plays the move that improves the evaluation most; see evaluation.hpp.
/// `name` may end with `@file.json`: the evaluation weights then come from that file
/// (see `Weights`); nullptr if the name or the file is invalid.
[[nodiscard]] std::unique_ptr<Bot> make_bot(std::string_view name);
[[nodiscard]] std::unique_ptr<Bot> make_heuristic_bot(const Weights& weights);
/// `finalists` > 0: the best turn endings are played out until the next turn, with the opponents
/// answering with the heuristic.
[[nodiscard]] std::unique_ptr<Bot> make_beam_bot(unsigned width, unsigned depth, const Weights& weights,
                                                 unsigned finalists = 0);
[[nodiscard]] std::span<const std::string_view> bot_names();

}  // namespace iraklia::bots
