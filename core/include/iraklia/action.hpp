#pragma once

// Actions : un type valeur étiqueté de 64 octets (une ligne de cache), trivialement copiable.
// Les listes de paramètres (cases, îles…) ont une capacité maximale connue : pas d'allocation.

#include <cstdint>

#include "iraklia/tagged.hpp"
#include "iraklia/types.hpp"

namespace iraklia {

enum class ActionKind : std::uint8_t {
    place_bid,
    end_turn,
};

/// Miser sur un dieu (`amount` vaut 0 pour Apollon, qui est gratuit).
struct PlaceBid {
    static constexpr ActionKind kind = ActionKind::place_bid;
    PlayerId player = 0;
    God god = God::apollo;
    std::uint8_t amount = 0;
};

/// Terminer son tour d'actions. Le premier joueur d'Apollon indique l'île à bénir (`apollo_island`,
/// 0 pour aucune).
struct EndTurn {
    static constexpr ActionKind kind = ActionKind::end_turn;
    PlayerId player = 0;
    IslandId apollo_island = 0;
};

using Action = Tagged<ActionKind, 64, 64>;
static_assert(sizeof(Action) == 64, "une action tient dans une ligne de cache");

}  // namespace iraklia
