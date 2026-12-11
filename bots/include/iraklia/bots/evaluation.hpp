#pragma once

// Évaluation d'une position : un score par joueur, écrit à la main (poids à régler par auto-jeu
// plus tard). Sert aux bots qui regardent un coup ou plusieurs à l'avance.

#include <array>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

#include "iraklia/board.hpp"
#include "iraklia/state.hpp"

namespace iraklia::bots {

/// Valeur d'une victoire : bien au-dessus de tout ce que l'économie peut rapporter.
inline constexpr double kWinScore = 1000.0;

/// Les poids de l'évaluation. Chaque champ est un nombre de points par unité (sauf `gold_cap`,
/// un plafond de PO). Ils sont réglés par auto-jeu (`iraklia-tune`) ; `metropolis` sert d'unité.
struct Weights {
    double metropolis = 100.0;
    double building_type = 6.0;  // chacun des 4 types de bâtiments possédé (4 = une Métropole)
    double building = 3.0;
    double philosopher = 5.0;  // le 4e devient une Métropole
    double island = 4.0;
    double income = 5.0;  // par PO de revenu
    double gold = 1.0;
    double gold_cap = 14.0;  // au-delà, les PO ne valent presque plus rien
    double troop = 2.0;
    double fleet = 1.5;
    double priest = 2.0;

    static constexpr std::size_t kCount = 11;
    /// Les champs, dans l'ordre de `kNames`.
    static constexpr std::array<double Weights::*, kCount> kFields{
        &Weights::metropolis, &Weights::building_type, &Weights::building, &Weights::philosopher,
        &Weights::island,     &Weights::income,        &Weights::gold,     &Weights::gold_cap,
        &Weights::troop,      &Weights::fleet,         &Weights::priest};
    static constexpr std::array<std::string_view, kCount> kNames{
        "metropolis", "building_type", "building", "philosopher", "island", "income",
        "gold",       "gold_cap",      "troop",    "fleet",       "priest"};

    [[nodiscard]] double& at(std::size_t index) { return this->*kFields[index]; }
    [[nodiscard]] double at(std::size_t index) const { return this->*kFields[index]; }
};

[[nodiscard]] std::expected<Weights, std::string> load_weights(const std::filesystem::path& file);
[[nodiscard]] std::expected<void, std::string> save_weights(const std::filesystem::path& file,
                                                            const Weights& weights);

struct Evaluation {
    std::array<double, kMaxPlayers> score{};  // indexé par joueur - 1
};

/// Le score de chaque joueur : Métropoles, avancement vers la suivante (types de bâtiments,
/// Philosophes), îles, revenus, PO, armées. Partie finie : les vainqueurs valent `kWinScore`.
[[nodiscard]] Evaluation evaluate(const Board& board, const State& state, const Weights& weights = {});

/// L'avantage de `me` : son score moins la moyenne de ceux des autres.
[[nodiscard]] double advantage(const Evaluation& evaluation, PlayerId me, unsigned players);

}  // namespace iraklia::bots
