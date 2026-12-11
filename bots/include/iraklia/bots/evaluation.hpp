#pragma once

// Évaluation d'une position : un score par joueur, écrit à la main (poids à régler par auto-jeu
// plus tard). Sert aux bots qui regardent un coup ou plusieurs à l'avance.

#include <array>

#include "iraklia/board.hpp"
#include "iraklia/state.hpp"

namespace iraklia::bots {

/// Valeur d'une victoire : bien au-dessus de tout ce que l'économie peut rapporter.
inline constexpr double kWinScore = 1000.0;

struct Evaluation {
    std::array<double, kMaxPlayers> score{};  // indexé par joueur - 1
};

/// Le score de chaque joueur : Métropoles, avancement vers la suivante (types de bâtiments,
/// Philosophes), îles, revenus, PO, armées. Partie finie : les vainqueurs valent `kWinScore`.
[[nodiscard]] Evaluation evaluate(const Board& board, const State& state);

/// L'avantage de `me` : son score moins la moyenne de ceux des autres.
[[nodiscard]] double advantage(const Evaluation& evaluation, PlayerId me, unsigned players);

}  // namespace iraklia::bots
