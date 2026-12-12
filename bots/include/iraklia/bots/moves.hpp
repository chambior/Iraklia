#pragma once

// Les coups que les bots examinent : les coups légaux du cœur (`legal_actions`), plus des variantes que
// le générateur du cœur ne produit pas et qui comptent en partie.
//
//  - Polyphème : le cœur repousse chaque flotte vers la première case libre. Un joueur choisit l'ordre
//    et les cases pour coincer les flottes adverses : une flotte qui ne peut aller nulle part est
//    détruite. On ajoute, pour chaque île, les poussées qui détruisent le plus de flottes adverses.

#include "iraklia/action.hpp"
#include "iraklia/board.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/state.hpp"

namespace iraklia::bots {

void bot_actions(const Board& board, const State& state, ActionList& out);

/// Les poussées de Polyphème posé sur `island` qui détruisent le plus de flottes adverses (et le moins
/// des nôtres). `destroyed` : flottes adverses détruites moins les nôtres.
[[nodiscard]] PolyphemusEffect best_polyphemus(const Board& board, const State& state, PlayerId player,
                                               IslandId island, int& destroyed);

}  // namespace iraklia::bots
