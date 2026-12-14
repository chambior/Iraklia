#pragma once

// Annulation du tour (docs/annulation.md) : le moteur dit, pour chaque coup joué, s'il peut être annulé.
// La pile des sauvegardes vit au serveur ; le cœur ne fait que classer le coup.
//
// Règle unique : un coup est irréversible s'il a révélé une information à quelqu'un, ou s'il a fait
// décider un autre joueur. Révèlent une information : les dés (tout combat), le Griffon (l'or de la
// cible), la carte retournée par Zeus. Le remélange de la Chimère et le Sphinx ne révèlent rien (la vue
// d'un joueur ne donne que le nombre de cartes de la pioche) : ils restent annulables.

#include <cstdint>
#include <span>
#include <string_view>

#include "iraklia/events.hpp"
#include "iraklia/state.hpp"

namespace iraklia {

enum class UndoStep : std::uint8_t {
    outside,       // joué hors du tour d'un dieu (enchères, partie finie) : rien à annuler
    reversible,    // peut être annulé : le serveur garde l'état d'avant
    irreversible,  // a révélé une information ou fait décider un autre joueur : on ne remonte plus avant
    turn_over,     // a terminé le tour du dieu (dieu suivant, fin du cycle ou de la partie)
};

/// Classe un coup que `player` vient de jouer avec succès : `before` est l'état d'avant, `events` ce
/// que le coup a produit et `after` l'état d'après.
[[nodiscard]] UndoStep undo_step(const State& before, PlayerId player, std::span<const Event> events,
                                 const State& after);

[[nodiscard]] std::string_view to_string(UndoStep step) noexcept;

}  // namespace iraklia
