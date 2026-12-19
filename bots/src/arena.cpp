#include "iraklia/bots/arena.hpp"

#include "iraklia/engine.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/sink.hpp"

namespace iraklia::bots {

GameResult play_game(const Board& board, std::span<const std::unique_ptr<Bot>> bots, std::uint64_t seed,
                     std::uint32_t max_actions) {
    GameResult result;
    Pcg32Rng rng(seed);               // the game's randomness (dice, draw pile)
    Pcg32Rng thinking(seed ^ 0x9e3779b97f4a7c15ULL);  // the bots' own, kept apart: their choices do not change the dice
    NullSink sink;
    auto created = new_game(board, rng, sink);
    if (!created) {
        result.failed = true;
        return result;
    }
    State state = *created;
    while (state.phase != Phase::finished && result.actions < max_actions) {
        const PlayerId player = current_player(state);
        if (player == 0 || player > bots.size()) {
            result.failed = true;
            break;
        }
        const Action action = bots[player - 1U]->choose(board, state, thinking);
        if (apply(board, state, action, rng, sink) != ErrorCode::ok) {
            result.failed = true;
            break;
        }
        ++result.actions;
    }
    result.finished = state.phase == Phase::finished;
    result.winners = state.winners;
    result.cycles = state.cycle;
    return result;
}

}  // namespace iraklia::bots
