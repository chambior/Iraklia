#pragma once

// Jouer sur le serveur : le bot ne reçoit que la vue d'un joueur (`state_view`, docs/protocol.md) où la
// pioche des créatures et les dieux cachés ne sont que des nombres et où l'or des autres est masqué.
// On reconstruit un `State` jouable : l'or des adversaires est suivi grâce aux événements (tous publics),
// l'ordre des cartes cachées est tiré au hasard parmi les cartes possibles (comme le ferait un joueur).

#include <array>
#include <expected>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "iraklia/board.hpp"
#include "iraklia/rng.hpp"
#include "iraklia/state.hpp"
#include "iraklia/types.hpp"

namespace iraklia::bots {

/// L'or de chaque joueur, tenu à jour à partir des événements du protocole (`event_to_json`).
class GoldTracker {
public:
    GoldTracker();
    /// Les événements d'une action (un `update` du serveur), au format du protocole. Un déplacement payé
    /// (Poséidon, Arès : 1 PO) n'a pas son prix dans l'événement : il se reconnaît à ce qu'aucune créature
    /// n'a été achetée dans la même action. Seul le prix d'avance du Kraken reste inconnu.
    /// `TurnRewound` (annulation, 1.0.5) remet l'or d'avant les `undone` dernières actions.
    void on_events(const nlohmann::json& events);
    [[nodiscard]] std::uint16_t gold(PlayerId player) const { return static_cast<std::uint16_t>(gold_[player]); }
    void set(PlayerId player, std::uint16_t gold) { gold_[player] = gold; }

private:
    using Golds = std::array<int, kMaxPlayers + 1>;
    Golds gold_{};
    std::vector<Golds> before_;  // l'or avant chacune des dernières actions (pour les annulations)
};

/// L'état tel que `seat` le voit, complété : or des autres pris dans `gold`, pioche et dieux cachés
/// tirés avec `rng` parmi ce qui n'est pas visible.
[[nodiscard]] std::expected<State, std::string> state_from_view(const Board& board, const nlohmann::json& view,
                                                               PlayerId seat, const GoldTracker& gold, Pcg32Rng& rng);

}  // namespace iraklia::bots
