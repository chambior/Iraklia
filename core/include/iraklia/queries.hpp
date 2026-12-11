#pragma once

// Questions simples sur un état (fonctions pures). Portage de `queries.py`.

#include <cstdint>

#include "iraklia/board.hpp"
#include "iraklia/state.hpp"

namespace iraklia {

[[nodiscard]] std::uint8_t owned_island_count(const Board& board, const State& state, PlayerId player);
[[nodiscard]] std::uint8_t metropolis_count(const Board& board, const State& state, PlayerId player);

}  // namespace iraklia
