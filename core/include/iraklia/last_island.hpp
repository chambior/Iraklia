#pragma once

// Attacking a player's last island: the proof that the game ends at the end of the round
// (docs/derniere-ile.md, §4 and §5). Pure functions, no I/O.

#include <cstdint>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "iraklia/board.hpp"
#include "iraklia/state.hpp"

namespace iraklia {

/// Verdict on a last-island conquest.
struct LastIslandCheck {
    bool allowed = false;      // the conquest is allowed
    bool clear_track = false;  // allowed only with the obligation to buy the remaining creatures (§6)
    std::string reason;        // why it is refused (in French), empty if it is allowed
    // The same refusal for translation (docs/protocol.md, `last_island.<code>`): a stable id, empty
    // if allowed, and the values the text is built from.
    std::string code;
    std::vector<std::pair<std::string, std::variant<int, std::string>>> args;
};

/// A remaining turn of the round, after the attacker's (order R, §2).
struct RemainingTurn {
    ActionSlot slot{};
    std::uint32_t creatures = 0;  // Acc: bit = Creature (§5.2)
    std::uint16_t takes = 0;      // Take: bit = IslandId, a fixed set containing the player's islands (§5.3)
};

/// A creature's bit in `RemainingTurn::creatures`.
[[nodiscard]] constexpr std::uint32_t creature_bit(Creature creature) noexcept {
    return creature == Creature::none ? 0U : 1U << static_cast<unsigned>(creature);
}

/// `player`'s Metropolises right after a conquest, in state `after`: their own, plus the one owed
/// to them if they have all 4 building types and an island without a Metropolis to hold it (§4, P0).
[[nodiscard]] unsigned metropolises_after_conquest(const Board& board, const State& after, PlayerId player);

/// The remaining turns (R), each with Acc and Take computed in the post-conquest state `after`.
/// The current turn (`after.action_cursor`) is the attacker's.
[[nodiscard]] std::vector<RemainingTurn> remaining_threats(const Board& board, const State& after);

/// End-of-game certificate (§4 and §5) in the post-conquest state `after` (§2: after buying the
/// attack card, the island taken by the attacker). Conservative: refuses as soon as a sequence of takes
/// by the players still to play can leave everyone below the number of Metropolises needed to win.
[[nodiscard]] LastIslandCheck last_island_certificate(const Board& board, const State& after, PlayerId attacker);

/// The state where the remaining creatures on the track have gone to the discard pile (§6).
[[nodiscard]] State with_empty_track(const State& state);

/// Purchase plan (§6.4): `attacker`, whose turn it is, can buy the remaining creatures on the track
/// in an order and with legal effects such that the proof holds after each purchase (track assumed
/// emptied). The Metropolis owed, if any, is founded first, with a placement that keeps the proof.
[[nodiscard]] bool clear_plan_exists(const Board& board, const State& state, PlayerId attacker);

/// Full verdict (§5 and §6): allowed as is, allowed with the obligation to clear the track (if a
/// purchase plan exists), or refused with its reason.
[[nodiscard]] LastIslandCheck last_island_verdict(const Board& board, const State& after, PlayerId attacker);

}  // namespace iraklia
