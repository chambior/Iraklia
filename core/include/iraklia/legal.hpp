#pragma once

// Coups légaux : qui doit décider, et quelles actions il peut jouer. Base des bots à recherche.
// Portage de `server/src/iraklia/legal.py`, dont on retrouve les mêmes simplifications (tout coup
// produit est légal, mais certains coups légaux ne sont pas produits) :
//
//  - recruter : une unité par action (le prix ne dépend que du nombre d'unités déjà recrutées ce
//    tour, donc enchaîner des actions revient au même) ;
//  - flottes : déplacements sans ramassage ni dépôt en route ; Sylphe : un seul groupe, mené case
//    par case le long d'un plus court chemin ;
//  - Sphinx : on rachète un seul pion ; Polyphème : repousse chaque flotte vers la première case
//    libre ; Kraken : se pose sur des flottes adverses (jusqu'à 3 cases voisines).
//
// La légalité reste définie à un seul endroit : `apply`. Le générateur énumère les candidats à
// partir de l'état (avec des masques de bits pour les cases et les îles), écarte ceux qui sont
// impossibles à coup sûr (case occupée, créature trop chère…), puis fait essayer chacun à `apply`
// sur une copie de l'état (quelques centaines d'octets). Aucune règle n'est donc écrite deux fois.

#include <array>
#include <cstddef>

#include "iraklia/action.hpp"
#include "iraklia/board.hpp"
#include "iraklia/state.hpp"

namespace iraklia {

/// Capacité de la liste. Les parties jouées au hasard dépassent rarement 300 coups légaux, mais une Chimère
/// devant une grosse défausse (Pégase copié : départs × arrivées × troupes) dépasse 1000 ; au-delà de cette
/// taille la liste s'arrête et `truncated()` devient vrai. Grande : à allouer sur le tas.
inline constexpr std::size_t kMaxLegalActions = 2048;

/// Liste d'actions de capacité fixe, fournie par l'appelant (aucune allocation, réutilisable).
class ActionList {
public:
    void clear() noexcept {
        size_ = 0;
        truncated_ = false;
    }
    /// Ajoute une action ; si la liste est pleine, la garde de côté et signale la troncature.
    void push(const Action& action) noexcept {
        if (size_ == kMaxLegalActions) {
            truncated_ = true;
            return;
        }
        items_[size_++] = action;
    }

    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }
    [[nodiscard]] bool truncated() const noexcept { return truncated_; }
    [[nodiscard]] const Action& operator[](std::size_t index) const noexcept { return items_[index]; }
    [[nodiscard]] const Action* begin() const noexcept { return items_.data(); }
    [[nodiscard]] const Action* end() const noexcept { return items_.data() + size_; }

private:
    std::array<Action, kMaxLegalActions> items_{};
    std::size_t size_ = 0;
    bool truncated_ = false;
};

/// Joueur qui doit décider (miser, jouer son dieu, choisir une retraite, fonder la Métropole due
/// après une conquête) ; 0 si la partie est finie.
[[nodiscard]] PlayerId current_player(const State& state);

/// Remplit `out` (vidée d'abord) avec les actions que `current_player` peut jouer, sans doublon.
void legal_actions(const Board& board, const State& state, ActionList& out);

}  // namespace iraklia
