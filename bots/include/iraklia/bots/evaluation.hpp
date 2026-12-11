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

    // Offrandes (voir offerings.hpp). `smart_bids` = 0 rend les anciennes mises (valeur fixe par dieu).
    double smart_bids = 1.0;
    double bid_cost = 1.0;       // coût d'un PO misé, en unités de `gold`
    double hold_base = 0.4;      // chance de garder un dieu après une mise nulle...
    double hold_slope = 0.06;    // ... plus ceci par PO misé
    double denial = 0.5;         // part de la menace d'un adversaire qu'on compte en le privant d'un dieu
    double creature_pull = 10.0; // Zeus : une créature clé de la piste, à portée de nos PO
    double early = 0.5;          // Poséidon et Arès valent plus au début de partie
    double late = 0.5;           // Zeus et Athéna valent plus en fin de partie
    double rich = 0.05;          // Poséidon vaut moins à fort revenu

    // Menaces militaires (voir `Threat`).
    double big_army = 2.0;       // par troupe au-delà de 2 sur la plus grosse armée (jusqu'à 5)
    double conquest = 15.0;      // une cité adverse prenable (Arès ou Pégase), doublé si ça fait gagner
    double paths = 8.0;          // par voie de victoire ouverte au-delà de la première
    double threat_bid = 10.0;    // offrandes : Arès quand la conquête passe par lui, Zeus pour chercher Pégase

    static constexpr std::size_t kCount = 24;
    /// Les champs, dans l'ordre de `kNames`.
    static constexpr std::array<double Weights::*, kCount> kFields{
        &Weights::metropolis, &Weights::building_type, &Weights::building, &Weights::philosopher,
        &Weights::island,     &Weights::income,        &Weights::gold,     &Weights::gold_cap,
        &Weights::troop,      &Weights::fleet,         &Weights::priest,
        &Weights::smart_bids, &Weights::bid_cost,      &Weights::hold_base, &Weights::hold_slope,
        &Weights::denial,     &Weights::creature_pull, &Weights::early,     &Weights::late,
        &Weights::rich,       &Weights::big_army,      &Weights::conquest,  &Weights::paths,
        &Weights::threat_bid};
    static constexpr std::array<std::string_view, kCount> kNames{
        "metropolis", "building_type", "building", "philosopher", "island", "income",
        "gold",       "gold_cap",      "troop",    "fleet",       "priest",
        "smart_bids", "bid_cost",      "hold_base", "hold_slope",  "denial",
        "creature_pull", "early",      "late",     "rich",        "big_army",
        "conquest",   "paths",         "threat_bid"};

    [[nodiscard]] double& at(std::size_t index) { return this->*kFields[index]; }
    [[nodiscard]] double at(std::size_t index) const { return this->*kFields[index]; }
};

[[nodiscard]] std::expected<Weights, std::string> load_weights(const std::filesystem::path& file);
[[nodiscard]] std::expected<void, std::string> save_weights(const std::filesystem::path& file,
                                                            const Weights& weights);

/// Ce qu'un joueur peut faire contre les cités (Métropoles) adverses avec sa plus grosse armée :
/// une armée plus forte que la défense de l'île (troupes, Minotaure, Forteresses et Métropoles),
/// qui l'atteint par une chaîne de ses flottes (Arès) ou par Pégase (visible sur la piste, à
/// portée de ses PO, pas de Chiron sur l'île).
struct Threat {
    unsigned biggest_army = 0;  // troupes (Minotaure compris) de sa plus grosse armée
    bool via_ares = false;
    bool via_pegasus = false;
    bool weaker_target = false;  // une cité adverse plus faible que sa plus grosse armée, atteignable ou non
    bool winning = false;        // la prise donnerait la victoire
};

[[nodiscard]] Threat conquest_threat(const Board& board, const State& state, PlayerId player);

/// Nombre de Métropoles qui fait gagner (3 à 2 joueurs, 2 sinon).
[[nodiscard]] unsigned metropolises_to_win(const State& state);

struct Evaluation {
    std::array<double, kMaxPlayers> score{};  // indexé par joueur - 1
};

/// Le score de chaque joueur : Métropoles, avancement vers la suivante (types de bâtiments,
/// Philosophes), îles, revenus, PO, armées. Partie finie : les vainqueurs valent `kWinScore`.
[[nodiscard]] Evaluation evaluate(const Board& board, const State& state, const Weights& weights = {});

/// L'avantage de `me` : son score moins la moyenne de ceux des autres.
[[nodiscard]] double advantage(const Evaluation& evaluation, PlayerId me, unsigned players);

}  // namespace iraklia::bots
