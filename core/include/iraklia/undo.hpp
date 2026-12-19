#pragma once

// Turn undo (docs/annulation.md): for each move played, the engine says whether it can be undone.
// The stack of saved states lives on the server; the core only classifies the move.
//
// Single rule: a move is irreversible if it revealed information to someone, or if it made another
// player decide. What reveals information: dice (any battle), the Griffin (the target's gold), the
// card turned over by Zeus. The Chimera's reshuffle and the Sphinx reveal nothing (a player's view
// only gives the number of cards in the draw pile): they stay undoable.

#include <cstdint>
#include <span>
#include <string_view>

#include "iraklia/events.hpp"
#include "iraklia/state.hpp"

namespace iraklia {

enum class UndoStep : std::uint8_t {
    outside,       // played outside a god's turn (bidding, game over): nothing to undo
    reversible,    // can be undone: the server keeps the previous state
    irreversible,  // revealed information or made another player decide: no undoing past it
    turn_over,     // ended the god's turn (next god, end of the round or of the game)
};

/// Classifies a move `player` has just played successfully: `before` is the state before, `events`
/// what the move produced and `after` the state after.
[[nodiscard]] UndoStep undo_step(const State& before, PlayerId player, std::span<const Event> events,
                                 const State& after);

[[nodiscard]] std::string_view to_string(UndoStep step) noexcept;

}  // namespace iraklia
