#pragma once

// Offrandes : ce que vaut un dieu pour un joueur, et la mise qui en découle.
//
// Un dieu vaut ce qu'il permet ce cycle : une Métropole (4 types de bâtiments, ou 4 Philosophes),
// un bâtiment qui manque, des recrues, une créature clé à portée (Zeus), le revenu d'Apollon ; plus
// ce qu'il permet aux adversaires (on les en prive : `denial`). L'importance relative des dieux
// change avec la partie : Poséidon et Arès tôt, Zeus et Athéna tard, Poséidon moins à fort revenu.

#include "iraklia/action.hpp"
#include "iraklia/board.hpp"
#include "iraklia/bots/evaluation.hpp"
#include "iraklia/state.hpp"

namespace iraklia::bots {

/// Combien de Métropoles le joueur peut obtenir en un tour avec ce dieu (0, 1 ou 2), avec les PO
/// qu'il a : bâtiment manquant qui complète les 4 types, 4e Philosophe (Athéna).
[[nodiscard]] unsigned metropolises_with(const Board& board, const State& state, PlayerId player, God god);

/// Valeur du dieu pour `me`, en unités de l'évaluation (menace pour les adversaires comprise).
[[nodiscard]] double god_value(const Board& board, const State& state, PlayerId me, God god, const Weights& weights);

/// Score d'une mise : chance de garder le dieu × sa valeur − les PO payés.
[[nodiscard]] double bid_score(const Board& board, const State& state, const PlaceBid& bid, const Weights& weights);

}  // namespace iraklia::bots
