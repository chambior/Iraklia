#pragma once

// Legal moves: who must decide, and which actions they can play. Basis of the search bots.
// Port of `server/src/iraklia/legal.py`, with the same simplifications (every move generated is
// legal, but some legal moves are not generated):
//
//  - recruiting: one unit per action (the price depends only on the number of units already
//    recruited this turn, so chaining actions comes to the same);
//  - fleets: moves with no pick-up or drop-off on the way; Sylph: a single group, led hex by hex
//    along a shortest path;
//  - Sphinx: buys back a single token; Polyphemus: pushes each fleet to the first free hex;
//    Kraken: lands on enemy fleets (up to 3 neighbouring hexes).
//
// Legality stays defined in one place: `apply`. The generator enumerates candidates from the
// state (with bit masks for hexes and islands), discards those that are surely impossible
// (occupied hex, creature too expensive...), then has `apply` try each one on a copy of the state
// (a few hundred bytes). So no rule is written twice.

#include <array>
#include <cstddef>

#include "iraklia/action.hpp"
#include "iraklia/board.hpp"
#include "iraklia/state.hpp"

namespace iraklia {

/// List capacity. Randomly played games rarely exceed 300 legal moves, but a Chimera facing a large
/// discard pile (Pegasus copied: origins × destinations × troops) exceeds 1000; past this size the
/// list stops and `truncated()` becomes true. Large: allocate it on the heap.
inline constexpr std::size_t kMaxLegalActions = 2048;

/// Fixed-capacity action list, supplied by the caller (no allocation, reusable).
class ActionList {
public:
    void clear() noexcept {
        size_ = 0;
        truncated_ = false;
    }
    /// Adds an action; if the list is full, drops it and flags the truncation.
    void push(const Action& action) noexcept {
        if (size_ == kMaxLegalActions) {
            truncated_ = true;
            return;
        }
        items_[size_++] = action;
    }

    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }
    [[nodiscard]] bool truncated() const noexcept { return truncated_; }
    [[nodiscard]] const Action& operator[](std::size_t index) const noexcept { return items_[index]; }
    [[nodiscard]] const Action* begin() const noexcept { return items_.data(); }
    [[nodiscard]] const Action* end() const noexcept { return items_.data() + size_; }

private:
    std::array<Action, kMaxLegalActions> items_{};
    std::size_t size_ = 0;
    bool truncated_ = false;
};

/// Player who must decide (bid, play their god, choose a retreat, found the Metropolis owed after a
/// conquest); 0 if the game is over.
[[nodiscard]] PlayerId current_player(const State& state);

/// Fills `out` (cleared first) with the actions `current_player` can play, without duplicates.
void legal_actions(const Board& board, const State& state, ActionList& out);

}  // namespace iraklia
