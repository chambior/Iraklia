#pragma once

// The arena: plays bots against each other. A game is entirely determined by its seed (board,
// dice, bot choices), so results do not depend on the number of threads.

#include <cstdint>
#include <memory>
#include <span>

#include "iraklia/bots/bot.hpp"

namespace iraklia::bots {

struct GameResult {
    std::uint8_t winners = 0;     // bit mask: bit (player - 1); 0 if the game has no winner
    bool finished = false;        // true if the game ended before the action limit
    bool failed = false;          // true if a bot played a rejected move (bot bug)
    std::uint16_t cycles = 0;     // round reached
    std::uint32_t actions = 0;    // actions played (offerings included)
};

/// Plays a game: `bots[i]` takes seat `i + 1`. At most `max_actions` actions.
[[nodiscard]] GameResult play_game(const Board& board, std::span<const std::unique_ptr<Bot>> bots,
                                   std::uint64_t seed, std::uint32_t max_actions);

}  // namespace iraklia::bots
