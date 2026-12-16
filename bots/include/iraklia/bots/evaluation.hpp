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
    double grab = 0.0;           // Poséidon et Arès : cornes (et îles) qu'on peut prendre dans le tour (estimation
                                 // encore trop optimiste : désactivée, voir docs/bots.md)
    double apollo_tempo = 4.0;   // Apollon : le tour d'action perdu (3 et 4 joueurs)
    double blocking = 1.0;       // 1 : bloquer la victoire adverse (deux dieux à 2 joueurs, mise que l'adversaire ne
                                 // peut plus dépasser) et ne jamais se surenchérir avec un pion libre
    double reserve = 1.0;        // 1 : juger un dieu avec l'or qui reste après la mise
    double type_progress = 0.0;  // 1 : un type de bâtiment vaut selon la Métropole qu'il rapproche (l'Université,
                                 // sans pouvoir, ne vaut rien d'autre) ; activé dans tuned-v5 (2 joueurs) seulement
    double veto = 0.0;           // 1 : surenchérir sur le dieu d'un adversaire si son tour avec ce dieu nous coûte plus que toutes nos PO
    double rotation = 0.0;       // 1 : Zeus fait tourner la piste en jugeant la suite (arrêt optimal sur la pioche)
    double hostility = 0.0;      // avec un réseau, à 3 joueurs et plus : la baisse de la part de victoire du joueur en
                                 // tête (s'il nous devance) compte en plus de ce qu'elle nous rapporte (1 : deux fois)
    double win_watch = 0.0;      // 1 : aux offrandes (3 joueurs et plus), bloquer le dieu avec lequel un adversaire
                                 // gagnerait dans son tour (recherche de sa victoire, combats supposés heureux)

    // Avec un réseau de valeur : jugement = net_scale x logit(réseau) + hand_mix x avantage écrit à la main.
    double net_scale = 10.0;
    double hand_mix = 0.0;

    static constexpr std::size_t kCount = 31;
    /// Les champs, dans l'ordre de `kNames`.
    static constexpr std::array<double Weights::*, kCount> kFields{
        &Weights::metropolis, &Weights::building_type, &Weights::building, &Weights::philosopher,
        &Weights::island,     &Weights::income,        &Weights::gold,     &Weights::gold_cap,
        &Weights::troop,      &Weights::fleet,         &Weights::priest,
        &Weights::smart_bids, &Weights::bid_cost,      &Weights::hold_base, &Weights::hold_slope,
        &Weights::denial,     &Weights::creature_pull, &Weights::early,     &Weights::late,
        &Weights::rich,       &Weights::net_scale,     &Weights::hand_mix,  &Weights::grab,
        &Weights::apollo_tempo, &Weights::blocking, &Weights::reserve,
        &Weights::type_progress, &Weights::rotation, &Weights::veto, &Weights::hostility, &Weights::win_watch};
    static constexpr std::array<std::string_view, kCount> kNames{
        "metropolis", "building_type", "building", "philosopher", "island", "income",
        "gold",       "gold_cap",      "troop",    "fleet",       "priest",
        "smart_bids", "bid_cost",      "hold_base", "hold_slope",  "denial",
        "creature_pull", "early",      "late",     "rich",        "net_scale",
        "hand_mix", "grab", "apollo_tempo", "blocking", "reserve", "type_progress", "rotation", "veto", "hostility", "win_watch"};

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
