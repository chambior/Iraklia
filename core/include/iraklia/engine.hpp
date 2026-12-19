#pragma once

// Engine: `new_game` and `apply`. Port of `engine.py`.
//
//  - The state is modified in place, but an illegal action leaves it untouched: each handler
//    validates everything before changing anything. To "try" a move, apply it to a copy of the
//    state (a few hundred bytes).
//  - Events go out through the sink `S` (see sink.hpp); `NullSink` discards them.
//  - Randomness comes from `Rng`.

#include <expected>

#include "iraklia/action.hpp"
#include "iraklia/board.hpp"
#include "iraklia/error.hpp"
#include "iraklia/rng.hpp"
#include "iraklia/sink.hpp"
#include "iraklia/state.hpp"

namespace iraklia {

/// Creates the game and starts the first round.
template <EventSink S>
[[nodiscard]] std::expected<State, ErrorCode> new_game(const Board& board, Rng& rng, S& sink);

/// Plays an action. Returns `ErrorCode::ok`, or the reason it is illegal.
template <EventSink S>
[[nodiscard]] ErrorCode apply(const Board& board, State& state, const Action& action, Rng& rng,
                              S& sink);

extern template std::expected<State, ErrorCode> new_game<NullSink>(const Board&, Rng&, NullSink&);
extern template std::expected<State, ErrorCode> new_game<EventLog>(const Board&, Rng&, EventLog&);
extern template ErrorCode apply<NullSink>(const Board&, State&, const Action&, Rng&, NullSink&);
extern template ErrorCode apply<EventLog>(const Board&, State&, const Action&, Rng&, EventLog&);

}  // namespace iraklia
