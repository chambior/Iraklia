#pragma once

// Un bot choisit une action parmi les coups légaux quand c'est à lui de jouer. Il peut garder de la
// mémoire d'un appel à l'autre (une partie = un bot par siège).

#include <memory>
#include <span>
#include <string_view>

#include "iraklia/action.hpp"
#include "iraklia/board.hpp"
#include "iraklia/bots/evaluation.hpp"
#include "iraklia/bots/value_net.hpp"
#include "iraklia/rng.hpp"
#include "iraklia/state.hpp"

namespace iraklia::bots {

class Bot {
public:
    virtual ~Bot() = default;

    /// L'action à jouer. `state.phase` n'est pas `finished` et c'est à `current_player(state)`.
    [[nodiscard]] virtual Action choose(const Board& board, const State& state, Pcg32Rng& rng) = 0;
    [[nodiscard]] virtual std::string_view name() const noexcept = 0;
};

/// `random` : un coup légal au hasard (il termine rarement son tour avant d'avoir joué).
/// `heuristic` : joue le coup qui améliore le plus l'évaluation ; voir evaluation.hpp.
/// `name` peut finir par `@fichier.json` : les poids de l'évaluation (et des offrandes) viennent
/// alors de ce fichier (voir `Weights`) ; puis par `#réseau.bin` : le réseau de valeur remplace
/// l'évaluation écrite à la main (les offrandes gardent leurs poids). nullptr si invalide.
[[nodiscard]] std::unique_ptr<Bot> make_bot(std::string_view name);

/// Diagnostic de l'enchère cherchée (plan, drapeau 128) : écrit sur la sortie d'erreur la valeur de chaque mise
/// candidate et les victoires dans le cycle trouvées (joueur, dieu, or restant, créature retirée de la piste).
void set_auction_trace(bool on);
[[nodiscard]] std::unique_ptr<Bot> make_heuristic_bot(const Weights& weights,
                                                      std::shared_ptr<const ValueNet> net = nullptr);
/// `finalists` > 0 : les meilleures fins de tour sont jouées jusqu'au tour suivant, les adversaires
/// répondant avec l'heuristique, ou, si `reply_width` > 0, avec une recherche en faisceau
/// `reply_width` × `reply_depth` jugée par le réseau de leur point de vue. `samples` : nombre de
/// simulations des tours adverses par fin de tour (moyenne des jugements).
[[nodiscard]] std::unique_ptr<Bot> make_beam_bot(unsigned width, unsigned depth, const Weights& weights,
                                                 unsigned finalists = 0, std::shared_ptr<const ValueNet> net = nullptr,
                                                 unsigned reply_width = 0, unsigned reply_depth = 0,
                                                 unsigned samples = 1);
[[nodiscard]] std::span<const std::string_view> bot_names();

}  // namespace iraklia::bots
