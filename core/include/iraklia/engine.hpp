#pragma once

// Moteur : `new_game` et `apply`. Portage de `engine.py`.
//
//  - L'état est modifié en place, mais une action illégale le laisse intact : chaque gestionnaire
//    valide tout avant de modifier quoi que ce soit. Pour « essayer » un coup, on applique sur une
//    copie de l'état (quelques centaines d'octets).
//  - Les événements sortent par le puits `S` (voir sink.hpp) ; `NullSink` les supprime.
//  - Le hasard vient de `Rng`.

#include <expected>

#include "iraklia/action.hpp"
#include "iraklia/board.hpp"
#include "iraklia/error.hpp"
#include "iraklia/rng.hpp"
#include "iraklia/sink.hpp"
#include "iraklia/state.hpp"

namespace iraklia {

/// Crée la partie et lance le premier cycle.
template <EventSink S>
[[nodiscard]] std::expected<State, ErrorCode> new_game(const Board& board, Rng& rng, S& sink);

/// Joue une action. Renvoie `ErrorCode::ok`, ou la raison pour laquelle elle est illégale.
template <EventSink S>
[[nodiscard]] ErrorCode apply(const Board& board, State& state, const Action& action, Rng& rng,
                              S& sink);

extern template std::expected<State, ErrorCode> new_game<NullSink>(const Board&, Rng&, NullSink&);
extern template std::expected<State, ErrorCode> new_game<EventLog>(const Board&, Rng&, EventLog&);
extern template ErrorCode apply<NullSink>(const Board&, State&, const Action&, Rng&, NullSink&);
extern template ErrorCode apply<EventLog>(const Board&, State&, const Action&, Rng&, EventLog&);

}  // namespace iraklia
